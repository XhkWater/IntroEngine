@echo off
setlocal
pushd "%~dp0"
if not exist "build\IntroEngine.exe" (
    echo Build first with build.bat
    popd
    exit /b 1
)
start "" /wait "%~dp0build\IntroEngine.exe" --preview "%~dp0previews" --validation
echo Preview images are in "%~dp0previews"
echo Report:          "%~dp0previews\preview-report.txt"
popd
