# Packs the Release build into dist/DualSaver-Setup.exe with Inno Setup 6, see packaging/windows/DualSaver.iss.
# -Version and -Name make a second Setup to test updates with.
param(
    [string]$Version,
    [string]$Name = 'DualSaver-Setup'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$compiler = @("$env:LOCALAPPDATA\Programs", ${env:ProgramFiles(x86)}, $env:ProgramFiles) |
    ForEach-Object { "$_\Inno Setup 6\ISCC.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $compiler) {
    Write-Host 'Inno Setup 6 not found: winget install JRSoftware.InnoSetup' -ForegroundColor Red
    exit 1
}
if (-not $Version) {
    $Version = [regex]::Match((Get-Content "$root\dual-screensaver\Version.h" -Raw), '"(\d+\.\d+\.\d+)').Groups[1].Value
}

& $compiler /Qp "/DAppVersion=$Version" "/F$Name" "/O$root\dist" "$root\packaging\windows\DualSaver.iss"
exit $LASTEXITCODE
