@echo off
rem Run this script from an x64 Native Tools / Developer Command Prompt for Visual Studio.
setlocal
cl /nologo /std:c++17 /O2 /LD /MT /EHsc /utf-8 api_showcase.cpp /I ..\..\..\src\plugin /Fe:api_showcase.dll
if errorlevel 1 exit /b 1
echo Built api_showcase.dll next to plugin.json.
endlocal
