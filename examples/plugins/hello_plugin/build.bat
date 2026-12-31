@echo off
rem Build hello_plugin.dll. Works from a normal Command Prompt by locating Visual Studio automatically.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSINSTALL="
if exist "%VSWHERE%" (
  for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
)
if defined VSINSTALL if exist "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat"
where cl >nul 2>nul
if errorlevel 1 (
  echo Could not find the MSVC compiler. Install Visual Studio with "Desktop development with C++".
  exit /b 1
)
cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 hello_plugin.cpp /I ..\..\..\src\plugin /Fe:hello_plugin.dll
if errorlevel 1 exit /b 1
echo Built hello_plugin.dll next to plugin.json.
endlocal
