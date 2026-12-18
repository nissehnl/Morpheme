# Installs the built Morpheme plugins into the per-user VST3 folder (no administrator rights needed).
# %LOCALAPPDATA%\Programs\Common\VST3 is the standard user location from the VST3 spec; most hosts scan it.
param([switch]$GeneratorOnly)
$dstDir = Join-Path $env:LOCALAPPDATA "Programs\Common\VST3"
New-Item -ItemType Directory -Force $dstDir | Out-Null
$plugins = @(
    @{ src = "build\MorphemeGenerator_artefacts\Release\VST3\Morpheme Generator.vst3"; name = "Morpheme Generator.vst3" }
)
if (-not $GeneratorOnly) {
    $plugins += @{ src = "build\Morpheme_artefacts\Release\VST3\Morpheme.vst3"; name = "Morpheme.vst3" }
}
foreach ($p in $plugins) {
    $src = Join-Path $PSScriptRoot $p.src
    if (-not (Test-Path $src)) { Write-Host "Not built: $src"; continue }
    $dst = Join-Path $dstDir $p.name
    if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
    Copy-Item $src $dst -Recurse -Force
    Write-Host "Installed to $dst"
}
