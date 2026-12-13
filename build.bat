@echo off
setlocal EnableExtensions EnableDelayedExpansion
pushd "%~dp0"

rem Keep MSVC diagnostics and /showIncludes output in English so Ninja can parse them.
set "VSLANG=1033"

if not defined VULKAN_SDK (
    echo [IntroEngine] VULKAN_SDK is not set. Install the Vulkan SDK and reopen the terminal.
    goto :fail
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [IntroEngine] vswhere.exe was not found. Install Visual Studio with the C++ workload.
    goto :fail
)

set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VSDIR=%%i"
)
if not defined VSDIR (
    echo [IntroEngine] No Visual Studio C++ toolchain was found.
    goto :fail
)

echo [IntroEngine] Using Visual Studio: !VSDIR!
call "!VSDIR!\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 (
    echo [IntroEngine] Failed to initialize the MSVC environment.
    goto :fail
)

where ninja >nul 2>nul
if errorlevel 1 (
    set "PATH=!VSDIR!\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;!PATH!"
)

echo [IntroEngine] Configuring...
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 goto :fail

echo [IntroEngine] Building...
cmake --build build --parallel
if errorlevel 1 goto :fail

echo.
echo [IntroEngine] Build succeeded: build\IntroEngine.exe
echo [IntroEngine] Run:      build\IntroEngine.exe
echo [IntroEngine] Previews: build\IntroEngine.exe --preview previews --validation
popd
exit /b 0

:fail
popd
exit /b 1
