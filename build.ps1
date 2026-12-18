param([string]$Target = "all", [string]$Config = "Release")
$vs = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
$cmakeDir = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
}
$env:PATH = "$cmakeDir\CMake\bin;$cmakeDir\Ninja;$env:PATH"
Set-Location $PSScriptRoot
if (-not (Test-Path "build\build.ninja")) {
    cmake -S . -B build -G Ninja "-DCMAKE_BUILD_TYPE=$Config"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
cmake --build build --target $Target
exit $LASTEXITCODE
