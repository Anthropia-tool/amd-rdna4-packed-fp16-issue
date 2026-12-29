#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <cstring>
using namespace std;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 621;
__declspec(dllexport) extern const char* D3D12SDKPath = ".\\runtime\\";
}
#define OK(cmd) do { HRESULT hr_ = (cmd); if (FAILED(hr_)) { cerr << #cmd << " " << hex << hr_ << endl; return 2; } } while (0)
void require(bool ok, const char* msg) { if (!ok) throw runtime_error(msg); }
vector<char> readall(const fs::path& path) {
    ifstream f(path, ios::binary | ios::ate);
    require(f && f.tellg()>0, "input");
    vector<char> x(size_t(f.tellg()));
    f.seekg(0); f.read(x.data(),x.size()); require(bool(f),"read");
    return x;
}
void checkModule(const wchar_t* name, const fs::path& path) {
    wchar_t file[32768]{};
    auto h=GetModuleHandleW(name);
    require(h && GetModuleFileNameW(h,file,32768) && fs::equivalent(path,file), "unexpected runtime");

}
int wmain(int argc, wchar_t** argv) try {

    if(argc!=4) { cerr<<"Usage: repro gpu|warp shader.cso input.bin\n"; return 2; }
    const bool warp=wstring(argv[1])==L"warp";
    require(warp || wstring(argv[1])==L"gpu","adapter");
    constexpr UINT N=256, bytes=N*128;
    const auto file=fs::path(argv[2]).filename().string();
    const int cols=file.starts_with("Reduced")?17:32;
    auto src=readall(argv[3]), code=readall(argv[2]);
    require(src.size()==(32+N*16)*4+1024,"input size");
    fs::path custom;
    if(warp && _wgetenv(L"WARP_DLL")){
        custom=fs::absolute(_wgetenv(L"WARP_DLL"));
        require(LoadLibraryExW(custom.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)!=nullptr,"WARP_DLL");
    }
    ComPtr<IDXGIFactory6> factory;
    OK(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    if(warp) OK(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    else OK(factory->EnumAdapterByGpuPreference(0,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter)));
    DXGI_ADAPTER_DESC1 desc{}; OK(adapter->GetDesc1(&desc));
    const bool sw=(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)!=0;

    require(sw==warp,"wrong adapter type");
    cout<<file<<" "<<fs::path(argv[3]).filename().string()<<" "<<(warp?"WARP":"GPU")<<" "
        <<hex<<desc.VendorId<<":"<<desc.DeviceId<<dec<<endl;
    ComPtr<ID3D12Device> device;
    OK(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    checkModule(L"D3D12Core.dll",L"runtime/D3D12Core.dll");
    if(!custom.empty()) checkModule(L"d3d10warp.dll",custom);
    auto profile=file.starts_with("SM610")?D3D_SHADER_MODEL_6_10:D3D_SHADER_MODEL_6_6;
    D3D12_FEATURE_DATA_SHADER_MODEL sm{profile};
    OK(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&sm,sizeof sm));
    require(sm.HighestShaderModel>=profile,"unsupported shader model");
    D3D12_ROOT_PARAMETER rp[3]{};
    rp[0].ParameterType=rp[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    rp[2].Descriptor.ShaderRegister=1;
    D3D12_ROOT_SIGNATURE_DESC rd{3,rp};
    ComPtr<ID3DBlob> blob;
    OK(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
    ComPtr<ID3D12RootSignature> sig;
    OK(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&sig)));
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature=sig.Get(); pd.CS={code.data(),code.size()};
    ComPtr<ID3D12PipelineState> ps;
    OK(device->CreateComputePipelineState(&pd,IID_PPV_ARGS(&ps)));

    auto buffer=[&](UINT64 n,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state,bool uav=false){
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=type; heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC b{}; b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; b.Width=n;
        b.Height=b.DepthOrArraySize=b.MipLevels=b.SampleDesc.Count=1; b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(uav)b.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> x;
        require(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,state,nullptr,IID_PPV_ARGS(&x))),"buffer");
        return x;
    };
    auto upload=buffer(src.size(),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto input=buffer(src.size(),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    auto output=buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,true);
    auto poison=buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto readback=buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    void* a=nullptr;
    OK(upload->Map(0,nullptr,&a)); memcpy(a,src.data(),src.size()); upload->Unmap(0,nullptr);
    OK(poison->Map(0,nullptr,&a)); memset(a,0xff,bytes); poison->Unmap(0,nullptr);
    ComPtr<ID3D12CommandQueue> queue; D3D12_COMMAND_QUEUE_DESC qd{};
    OK(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> alloc;
    OK(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
    ComPtr<ID3D12GraphicsCommandList> cl;
    OK(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),ps.Get(),IID_PPV_ARGS(&cl)));
    auto transition=[&](ID3D12Resource* x,D3D12_RESOURCE_STATES old,D3D12_RESOURCE_STATES next){
        D3D12_RESOURCE_BARRIER br{}; br.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        br.Transition={x,0,old,next}; cl->ResourceBarrier(1,&br);
    };
    cl->CopyResource(input.Get(),upload.Get()); cl->CopyResource(output.Get(),poison.Get());
    transition(input.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    transition(output.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cl->SetComputeRootSignature(sig.Get());
    cl->SetComputeRootShaderResourceView(0,input->GetGPUVirtualAddress());
    cl->SetComputeRootUnorderedAccessView(1,output->GetGPUVirtualAddress());
    cl->SetComputeRootShaderResourceView(2,input->GetGPUVirtualAddress()+src.size()-1024);
    cl->Dispatch(N/64,1,1);
    transition(output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    cl->CopyResource(readback.Get(),output.Get());
    OK(cl->Close());
    ID3D12CommandList* cmds[]={cl.Get()}; queue->ExecuteCommandLists(1,cmds);
    ComPtr<ID3D12Fence> fence; OK(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    OK(queue->Signal(fence.Get(),1));
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr); require(event!=nullptr,"event");
    OK(fence->SetEventOnCompletion(1,event));
    auto status=WaitForSingleObject(event,30000); CloseHandle(event);
    require(status==WAIT_OBJECT_0,"GPU timeout");
    OK(device->GetDeviceRemovedReason());
    OK(readback->Map(0,nullptr,&a));

    // Both inputs contain only small integers. Decode binary16 independently.
    auto weight=[&](int layer,int i,int j){
        unsigned short h;
        memcpy(&h,src.data()+src.size()-1024+512*layer+32*i+2*j,2);
        int e=(h>>10)&31;
        require(e!=31,"invalid weight");
        double v=ldexp(double((h&1023)+(e?1024:0)),(e?e:1)-25);
        require(v==int(v) && v<=16,"unexpected weight");
        return h&32768?-int(v):int(v);
    };
    auto value=[&](int i){
        float v; memcpy(&v,src.data()+4*i,4);
        require(abs(v)<=32 && v==int(v),"unexpected input");
        return int(v);
    };
    int yErrors=0,zErrors=0,other=0;
    for(int id=0;id<int(N);++id){
        int ref[32]={};
        for(int k=0;k<cols;++k){
            int layer=k/16;
            int sum=value(k);
            for(int j=0;j<16;++j)
                sum+=weight(layer,k%16,j)*(layer?max(0,ref[j]):value(32+16*id+j));
            ref[k]=sum;
            float got; memcpy(&got,static_cast<char*>(a)+4*(32*id+k),4);
            if(got!=sum){
                if(!yErrors && !zErrors) cout<<"  first: vector "<<id<<(layer?" z[":" y[")<<k%16
                    <<"] expected "<<sum<<" got "<<got<<" x[3]="<<value(32+16*id+3)<<endl;
                if(layer) ++zErrors; else ++yErrors;
            }
            if(k==8 && got!=sum+2*value(32+16*id+3)) ++other;
        }
    }
    readback->Unmap(0,nullptr);
    cout<<"  y errors "<<yErrors<<", z errors "<<zErrors<<", total "<<yErrors+zErrors
        <<"/"<<N*cols<<endl;
    if(yErrors) cout<<"  vectors matching y[8] = reference + 2*x[3]: "<<N-other<<"/"<<N<<endl;
    return yErrors+zErrors?1:0;
} catch(const exception& e) { cerr<<e.what()<<endl; return 3; }
