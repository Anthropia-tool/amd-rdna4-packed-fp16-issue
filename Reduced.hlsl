// t0: biases and vectors. t1: two row-major 16x16 binary16 matrices.
StructuredBuffer<float> src : register(t0);
ByteAddressBuffer weights : register(t1);
RWStructuredBuffer<float> dst : register(u0);
#define R float

R weight(uint layer, uint i, uint j) {
    uint packed = weights.Load(512*layer + 32*i + 4*(j/2));
    return R(f16tof32((packed >> (16*(j%2))) & 65535));
}

[numthreads(64,1,1)]
void main(uint id : SV_DispatchThreadID) {
    R x[16], y[16];
    [unroll] for (uint j=0; j<16; j++) x[j]=R(src[32+16*id+j]);
    [unroll] for (uint i=0; i<16; i++) {
        precise R s=R(src[i]);
        [unroll] for (uint j=0; j<16; j++) s+=weight(0,i,j)*x[j];
        y[i]=s;
    }
    [unroll] for (uint k=0;k<16;k++) dst[32*id+k]=float(y[k]);
    [unroll] for (uint i=0; i<1; i++) {
        precise R s=R(src[16+i]);
        [unroll] for (uint j=0; j<16; j++) s+=weight(1,i,j)*max(y[j],R(0));
        
        dst[32*id+16+i]=float(s);
    }
}
