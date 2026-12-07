# Build local Windows : télécharge les dépendances si besoin, compile en Release, lance les tests.
# Usage : .\scripts\build.ps1            (build + tests)
#         .\scripts\build.ps1 -Pluginval (build + tests + pluginval niveau 5 sur VST3 et CLAP)
param([switch]$Pluginval)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
& (Join-Path $PSScriptRoot 'fetch_deps.ps1')
cmake -B build -S . -G "Visual Studio 18 2026" -A x64
if ($LASTEXITCODE -ne 0) { throw "Configuration CMake échouée" }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "Compilation échouée" }
& ".\build\tests\Release\BigMasterTests.exe"
if ($LASTEXITCODE -ne 0) { throw "Tests échoués" }
if ($Pluginval) {
    # pluginval est une application fenêtrée : Start-Process -Wait pour récupérer son code de sortie.
    # Il ne sait pas tester le format CLAP (il le prend pour du LV2) : VST3 seulement.
    $out = Join-Path $root 'build\pluginval'
    New-Item -ItemType Directory -Force $out | Out-Null
    $vst3 = Join-Path $env:CommonProgramFiles 'VST3\Big Master.vst3'
    $pr = Start-Process -FilePath (Join-Path $root 'tools\pluginval\pluginval.exe') -Wait -PassThru -NoNewWindow `
          -ArgumentList @('--strictness-level','5','--validate-in-process','--timeout-ms','600000','--output-dir',"`"$out`"",'--validate',"`"$vst3`"")
    if ($pr.ExitCode -ne 0) { throw "pluginval a échoué (journal dans $out)" }
}
Write-Host "OK"
