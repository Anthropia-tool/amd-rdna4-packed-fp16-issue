# D3D12 on AMD RDNA 4: wrong FP32 results with packed FP16 weights

[Version française](README_fr.md)

On a Radeon RX 9060 XT, the first vector of input B gives **−3 instead of −1** for y[8]. WARP agrees with the exact integer CPU reference. A second layer consumes the wrong value. This is ordinary scalar HLSL using `f16tof32` and FP32 arithmetic. No LinAlg, native FP16 arithmetic or wave intrinsics are required.

## Workaround

Change all five loop attributes from `[unroll]` to `[loop]` in [Full.hlsl](Full.hlsl). [Loop.hlsl](Loop.hlsl) keeps the packed weights and passes both inputs. DXC `-Od` also passes. Performance has not been measured.

## Reproduce without building

From the repository root in cmd.exe on Windows x64, run the first GPU command to reproduce in a single dispatch. The first two tests require SM 6.6. Omit the final argument 610 on each suite command to skip SM 6.10.

```bat
cd prebuilt
repro.exe gpu Reduced.cso inputB.bin
repro.exe warp Reduced.cso inputB.bin
run_all.bat gpu 610
run_all.bat warp 610
```

Expected: zero errors. Observed for Reduced B: **209 y errors + 123 z errors = 332 / 4352**. The first failing vector is 0. Exit codes: 0 exact, 1 mismatch, 2 or higher setup/runtime failure. Each suite case runs in a separate process. GPU selects the first high-performance adapter. Check the printed PCI IDs. WARP uses the system version unless you set `WARP_DLL` to the absolute path of a trusted x64 d3d10warp.dll. The recorded WARP run used 1.0.23.

## Tested configuration

- AMD Radeon RX 9060 XT (RDNA 4, 1002:7590), 26.20.12.04 (32.0.32012.4004)
- Windows 11 x64 (26300), Agility SDK 1.621.0, DXC 1.10.2611.19, WARP 1.0.23

## Results

Counts are incorrect scalar components across 256 vectors per input. Reduced writes 17 per vector, the other cases write 32. Strict and Full compiled to identical DXIL here.

| DXIL | DXC | RX 9060 XT A | RX 9060 XT B | WARP A / B |
|---|---|---:|---:|---:|
| Reduced | cs_6_6 -O3 | 323 | 332 | 0 / 0 |
| Full | cs_6_6 -O3 | 1275 | 1316 | 0 / 0 |
| Strict | cs_6_6 -O3 -Gis | 1275 | 1316 | 0 / 0 |
| NoOpt | cs_6_6 -Od | 0 | 0 | 0 / 0 |
| Loop | cs_6_6 -O3 | 0 | 0 | 0 / 0 |
| SM610 | cs_6_10 -O3 | 1275 | 1316 | 0 / 0 |

[GPU](output_rx9060xt.txt) · [WARP](output_warp.txt) · [DXIL](prebuilt/Reduced.dxil.txt) · [SHA-256](SHA256SUMS.txt)

The captured AMD DevDriver log includes an AmdLog access warning even for passing cases. The program completed readback and checked device status. The warning is separate from the numerical comparison.

## What goes wrong

[Reduced.hlsl](Reduced.hlsl) writes 16 first-layer values and one second-layer value. Full writes all 16 second-layer values. The first layer alone passed in a separate reduction test. Each weight is loaded as follows.

```hlsl
uint packed = weights.Load(512*layer + 32*i + 4*(j/2));
return R(f16tof32((packed >> (16*(j%2))) & 65535));
```

At byte offset 260 in t1 the word is `0xBC003C00`. Row 8, columns 2 and 3 encode +1 and −1. For all 512 vectors in the failing cases, observed y[8] equals reference y[8] + 2 × x[3]. This is consistent with using +1 twice. The exact instruction responsible is unknown. All inputs, products and sums are small integers, so the comparison requires no tolerance.

## Driver experiment

In a separate harness we ran the same SM 6.6 DXIL before, during and after a process-filtered Radeon Developer Panel override. With `dx12/Disable shader compiler optimizations=true`, Full A went 1275 → 0 → 1275, Full B 1316 → 0 → 1316 and Reduced B 332 → 0 → 332. With only `dx12/Disable floating-point optimizations=true`, Full A still had 1275 errors. The experiment suggests a driver optimization issue. It does not identify a specific pass. No other GPU or driver version was tested here.

To repeat manually, target only repro.exe in Driver Experiments, run the single Reduced B GPU command once per setting, then repeat without overrides. The scripts do not change driver settings.

## Build from source

Use an x64 Visual Studio Native Tools prompt with Windows SDK, Agility SDK 1.621.0 headers and DXC supporting SM 6.10. Adjust both example paths. Run from the repository root. The build reuses the shipped inputs and Microsoft runtime and leaves prebuilt intact.

```bat
set "AGILITY_INCLUDE=C:\SDK\Microsoft.Direct3D.D3D12.1.621.0\build\native\include"
set "DXC=C:\SDK\DXC\bin\x64\dxc.exe"
call build.bat
build\run_all.bat gpu 610
```

## Files

- [repro.cpp](repro.cpp) creates the D3D12 pipeline and computes an independent integer reference.
- Full, Reduced and Loop are HLSL sources. NoOpt, Strict and SM610 also use Full.
- [build.bat](build.bat) and [run_all.bat](run_all.bat) build and run the cases. The root runner uses prebuilt.
- prebuilt contains the x64 executable, compiled shaders, disassemblies, inputs and [Microsoft runtime terms](prebuilt/runtime/LICENSE.txt).
- Each binary input is little-endian. t0 starts with 32 float32 biases and 256 × 16 float32 features. t1 starts at byte 16512 and contains two row-major 16 × 16 binary16 matrices.
