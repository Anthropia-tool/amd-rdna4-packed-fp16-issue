@echo off
setlocal
cd /d "%~dp0"
if not defined AGILITY_INCLUDE (echo Set AGILITY_INCLUDE to Agility SDK build\native\include & exit /b 2)
if not defined DXC set "DXC=dxc.exe"
if not exist build mkdir build
if not exist build\runtime mkdir build\runtime
copy /y prebuilt\runtime\D3D12Core.dll build\runtime\ >nul || exit /b 2
copy /y prebuilt\input*.bin build\ >nul || exit /b 2
copy /y run_all.bat build\ >nul || exit /b 2
cl /nologo /EHsc /O2 /MT /std:c++20 /utf-8 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%AGILITY_INCLUDE%" repro.cpp d3d12.lib dxgi.lib /Fo:build\repro.obj /Fe:build\repro.exe || exit /b 2
"%DXC%" -T cs_6_6 -E main -HV 2021 -O3 -Ges -WX Reduced.hlsl -Fo build\Reduced.cso -Fc build\Reduced.dxil.txt || exit /b 2
"%DXC%" -T cs_6_6 -E main -HV 2021 -O3 -Ges -WX Full.hlsl -Fo build\Full.cso -Fc build\Full.dxil.txt || exit /b 2
"%DXC%" -T cs_6_6 -E main -HV 2021 -O3 -Ges -WX Loop.hlsl -Fo build\Loop.cso -Fc build\Loop.dxil.txt || exit /b 2
"%DXC%" -T cs_6_6 -E main -HV 2021 -Od -Ges -WX Full.hlsl -Fo build\NoOpt.cso -Fc build\NoOpt.dxil.txt || exit /b 2
"%DXC%" -T cs_6_6 -E main -HV 2021 -O3 -Gis -Ges -WX Full.hlsl -Fo build\Strict.cso -Fc build\Strict.dxil.txt || exit /b 2
"%DXC%" -T cs_6_10 -E main -HV 2021 -O3 -Ges -WX Full.hlsl -Fo build\SM610.cso -Fc build\SM610.dxil.txt || exit /b 2
exit /b 0
