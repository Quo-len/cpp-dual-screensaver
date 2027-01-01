# Runs the benchmark of one build, prints the report and keeps it under its own name in
# build/bench/results/. Run by `just bench` and `just bench-live`.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][ValidateSet('headless', 'live')][string]$Kind,
    [string]$Options = ''
)
$ErrorActionPreference = 'Stop'
$results = Join-Path (Split-Path $PSScriptRoot -Parent) 'build\bench\results'
New-Item -ItemType Directory -Force $results | Out-Null

$arguments = "--benchmark $(if ($Kind -eq 'live') { 'live ' })$Options".Trim()
$process = Start-Process $Exe $arguments -Wait -NoNewWindow -PassThru
Get-Content benchmark_report.txt
$saved = Join-Path $results ("{0}-{1}-run.txt" -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $Kind)
Copy-Item benchmark_report.txt $saved
Write-Host "Saved: $saved" -ForegroundColor Green
exit $process.ExitCode
