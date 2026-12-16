# Fabrique l'installateur Windows (Inno Setup 6 ou 7) à partir du build Release.
# Usage : .\scripts\make_installer.ps1     (après .\scripts\build.ps1)
# Résultat : installer\Output\<Nom> <version> Windows.exe
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$iss = Join-Path $root 'build\installer\BigMaster.iss'
if (-not (Test-Path $iss)) { throw "build\installer\BigMaster.iss absent : lancez d'abord .\scripts\build.ps1" }
$iscc = @(
    "$env:ProgramFiles\Inno Setup 7\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw "Inno Setup introuvable (ISCC.exe)" }
& $iscc /Q $iss
if ($LASTEXITCODE -ne 0) { throw "Inno Setup a échoué" }
Get-ChildItem (Join-Path $root 'installer\Output') -Filter *.exe | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { Write-Host "Installateur : $($_.FullName)" }
