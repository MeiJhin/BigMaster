# Télécharge les dépendances listées dans scripts/deps.txt dans external\ (Windows).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
New-Item -ItemType Directory -Force (Join-Path $root 'external') | Out-Null
foreach ($line in Get-Content (Join-Path $PSScriptRoot 'deps.txt')) {
    if ($line -match '^\s*#' -or $line.Trim() -eq '') { continue }
    $name, $url, $tag = $line -split '\s+'
    $dest = Join-Path $root "external\$name"
    if (-not (Test-Path $dest)) {
        git init -q $dest
        git -C $dest fetch -q --depth 1 $url $tag
        git -C $dest -c advice.detachedHead=false checkout -q FETCH_HEAD
        git -C $dest submodule update -q --init --recursive --depth 1
    }
}
