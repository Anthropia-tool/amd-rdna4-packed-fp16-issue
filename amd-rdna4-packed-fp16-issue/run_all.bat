@echo off
setlocal
cd /d "%~dp0"
if exist "prebuilt\repro.exe" cd prebuilt
if not exist ".\repro.exe" exit /b 2
set "adapter=gpu"
if /i "%~1"=="warp" set "adapter=warp"
set "rc=0"
for %%S in (Reduced Full Loop NoOpt Strict) do for %%I in (A B) do call :run %%S %%I
if /i "%~2"=="610" for %%I in (A B) do call :run SM610 %%I
exit /b %rc%
:run
.\repro.exe %adapter% %1.cso input%2.bin
if errorlevel 2 (set "rc=2") else if errorlevel 1 if "%rc%"=="0" set "rc=1"
exit /b 0
