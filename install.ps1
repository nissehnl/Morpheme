# Installs the built Morpheme plugins into the system VST3 folder (requires administrator rights).
#   Morpheme.vst3            the instrument (FL Studio, Ableton, Reaper, ...)
#   Morpheme Generator.vst3  pattern generator for hosts without MIDI instruments (Audacity: Generate menu)
$dstDir = "C:\Program Files\Common Files\VST3"
$plugins = @(
    @{ src = "build\Morpheme_artefacts\Release\VST3\Morpheme.vst3"; name = "Morpheme.vst3" },
    @{ src = "build\MorphemeGenerator_artefacts\Release\VST3\Morpheme Generator.vst3"; name = "Morpheme Generator.vst3" }
)
foreach ($p in $plugins) {
    $src = Join-Path $PSScriptRoot $p.src
    if (-not (Test-Path $src)) { Write-Host "Not built: $src"; continue }
    $dst = Join-Path $dstDir $p.name
    if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
    Copy-Item $src $dst -Recurse -Force
    Write-Host "Installed to $dst"
}
