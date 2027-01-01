# Build the port from Windows PowerShell via the project's MSYS2 (K:\msys64, or the folder in $env:MSYS2_ROOT).
#   .\scripts\build.ps1            incremental
#   .\scripts\build.ps1 -Regen     regenerate C from the EBOOT
#   .\scripts\build.ps1 -RuntimeOnly   what a release holds, no game code (needs no dump)
param([switch]$Regen, [int]$Jobs = 6, [string]$Game = 'ULUS10567', [switch]$RuntimeOnly)

$root = Split-Path $PSScriptRoot -Parent
$msys = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'K:\msys64' }   # where MSYS2 is
$env:MSYSTEM = 'UCRT64'
$env:CHERE_INVOKING = '1'
$env:MSYS2_PATH_TYPE = 'inherit'   # keep Windows python on PATH
$env:GAME = $Game
$env:JOBS = "$Jobs"
$env:RUNTIME_ONLY = if ($RuntimeOnly) { '1' } else { '' }
Push-Location $root
try {
    $flag = if ($Regen) { '--regen' } else { '' }
    & "$msys\usr\bin\bash.exe" -lc "bash scripts/build.sh $flag"
    exit $LASTEXITCODE
} finally { Pop-Location }
