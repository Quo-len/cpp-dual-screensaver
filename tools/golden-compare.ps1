# Checks that two builds draw the same pixels, alpha included, for much longer than the golden test:
# every 30th of 600 frames, at 1080p and an odd size. For speedups, which must not change the
# picture. Run by `just golden-compare`; exits 1 on a difference.
#   -Before    a commit, built into build/bench/, or the path of an .exe
#   -Options   savers by code name (default: all), `4k` to add that size, which takes much longer
param(
    [Parameter(Mandatory)][string]$Before,
    [Parameter(Mandatory)][string]$After,
    [string]$Options = ''
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\compare-builds.ps1"
$frames = 600
$words = @($Options -split '[\s,]+' | Where-Object { $_ })
$names = @(Get-Savers @($words | Where-Object { $_ -ne '4k' }))
$sizes = @(if ($words -contains '4k') { '3840x2160' }) + '1920x1080', '1277x719'
$exes = [ordered]@{ before = Get-Build $Before; after = Get-Build $After }
$work = Join-Path $bench 'golden'
New-Item -ItemType Directory -Force $work | Out-Null

$jobs = foreach ($size in $sizes) {
    foreach ($name in $names) {
        foreach ($side in $exes.Keys) {
            [pscustomobject]@{ Saver = $name; Size = $size; Side = $side; File = Join-Path $work "$name-$size-$side.txt"; Process = $null }
        }
    }
}
$limit = [Math]::Max(1, [int]([Environment]::ProcessorCount / 2))
foreach ($job in $jobs) {
    while (@($jobs | Where-Object { $_.Process -and -not $_.Process.HasExited }).Count -ge $limit) { Start-Sleep -Milliseconds 50 }
    if (Test-Path $job.File) { Remove-Item $job.File }
    $job.Process = Start-Process $exes[$job.Side] "--golden `"$($job.File)`" --update --size $($job.Size) --frames $frames $($job.Saver)" `
        -WorkingDirectory $work -WindowStyle Hidden -PassThru
    $null = $job.Process.Handle # without it, ExitCode stays empty
}
$jobs | ForEach-Object { $_.Process.WaitForExit() }

$same = 0
$different = 0
$skipped = @()
foreach ($pair in $jobs | Group-Object Saver, Size) {
    $first = $pair.Group[0]
    $codes = @($pair.Group | ForEach-Object { $_.Process.ExitCode })
    if ($codes[0] -eq 2 -and $codes[1] -eq 2) {
        $skipped += $first.Saver
        continue
    }
    $hashes = foreach ($job in $pair.Group) {
        $lines = @(if (Test-Path $job.File) { Get-Content $job.File })
        # Builds from before --size and --frames ignore them and write the standard run.
        if ($job.Process.ExitCode -ne 0 -or $lines.Count -lt 2 -or $lines[0] -notmatch "frame$frames at $($job.Size),") {
            Stop-WithMessage "The '$($job.Side)' build cannot do this run ($($job.Saver) at $($job.Size)); it may be too old."
        }
        , ($lines | Where-Object { $_ -match "^\d+ [0-9a-f]{16}( [0-9a-f]{16}){$($frames / 30)}$" } | ForEach-Object { $_ -split ' ' })
    }
    if (-not $hashes[0] -or $hashes[0].Count -ne $hashes[1].Count) { Stop-WithMessage "No complete hashes for $($first.Saver) at $($first.Size)." }
    $at = 1..($hashes[0].Count - 1) | Where-Object { $hashes[0][$_] -ne $hashes[1][$_] } | Select-Object -First 1
    if ($at) {
        ++$different
        Write-Host "  DIFFERENT  $($first.Saver) at $($first.Size), first seen in frame $(if ($at -eq 1) { 1 } else { ($at - 1) * 30 })" -ForegroundColor Red
    } else {
        ++$same
    }
}
if ($skipped) { Write-Host "Skipped, they show live data: $(($skipped | Sort-Object -Unique) -join ', ')" }
Write-Host "$same runs identical, $different different ($frames frames each)" -ForegroundColor $(if ($different) { 'Red' } else { 'Green' })
if ($different) { exit 1 }
