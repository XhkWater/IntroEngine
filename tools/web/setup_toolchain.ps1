param()
$ErrorActionPreference = "Stop"

# Installs only the compact WASI libc++ sysroot used by build_web.py.  The C++
# compiler is the normal Windows clang++ (LLVM 22) that is also used by the
# rest of the development tooling.
$toolsRoot = Split-Path -Parent $PSScriptRoot
$sysrootDir = Join-Path $toolsRoot "wasi-sysroot"
New-Item -ItemType Directory -Force -Path $sysrootDir | Out-Null
if (-not (Test-Path (Join-Path $sysrootDir "package.json"))) {
    Push-Location $sysrootDir
    try {
        npm init -y | Out-Null
    } finally {
        Pop-Location
    }
}
npm install --prefix $sysrootDir --no-audit --no-fund "wasi-sysroot-wasm32-wasip1@0.1.1"
if ($LASTEXITCODE -ne 0) {
    throw "npm install failed (exit $LASTEXITCODE)"
}

$clang = Get-Command clang++ -ErrorAction SilentlyContinue
if (-not $clang) {
    $fallback = "C:\Program Files\LLVM\bin\clang++.exe"
    if (Test-Path $fallback) {
        $clang = Get-Item $fallback
    }
}
if (-not $clang) {
    throw "clang++ was not found. Install LLVM 22 and reopen the terminal (or set INTRO_CLANGXX)."
}
& $clang.Source --version | Select-Object -First 1
Write-Host "WASI sysroot installed at $sysrootDir"
Write-Host "Web packaging is ready. Use File -> Package -> Web in Intro Engine."
