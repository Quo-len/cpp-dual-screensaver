# Compares the CPU use of two builds saver by saver. The builds take turns (before, after, after,
# before), so a PC that slows down halfway does not favor one of them. Run by `just bench-compare`.
#   -Before    a commit, built into build/bench/, or the path of an .exe
#   -Options   savers by code name (default: all), `headless` for a run without windows, `once` for
#              one turn each instead of two
# Live runs cover every monitor, and any input stops them. The same command then goes on with what is
# missing. Each finished comparison is saved as its own .txt and .csv in build/bench/results/.
param(
    [Parameter(Mandatory)][string]$Before,
    [Parameter(Mandatory)][string]$After,
    [string]$Options = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bench = Join-Path $root 'build\bench'
$results = Join-Path $bench 'results'
New-Item -ItemType Directory -Force $results | Out-Null

function Stop-WithMessage([string]$Text) {
    Write-Host $Text -ForegroundColor Red
    exit 1
}

function Get-Build([string]$Name) {
    if ($Name -like '*.exe') {
        if (-not (Test-Path $Name)) { Stop-WithMessage "No such file: $Name" }
        return (Resolve-Path $Name).Path
    }
    $commit = git -C $root rev-parse --verify --quiet "$Name^{commit}"
    if (-not $commit) { Stop-WithMessage "Neither an .exe nor a commit: $Name" }
    $source = Join-Path $bench $commit.Substring(0, 12)
    $exe = Join-Path $source 'build\windows-release\DualScreenSaver.exe'
    if (Test-Path $exe) { return $exe }

    Write-Host "==> Building $Name..." -ForegroundColor Cyan
    New-Item -ItemType Directory -Force $source | Out-Null
    $tar = "$source.tar"
    git -C $root archive -o $tar $commit
    & "$env:SystemRoot\System32\tar.exe" -xf $tar -C $source
    Remove-Item $tar
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath
    $log = "$source.log"
    cmd /c "cd /d `"$source`" && call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake --preset windows-release >`"$log`" 2>&1 && cmake --build --preset windows-release --target DualScreenSaver >>`"$log`" 2>&1"
    if ($LASTEXITCODE -ne 0) { Stop-WithMessage "The build failed, see $log" }
    return $exe
}

$words = @($Options -split '[\s,]+' | Where-Object { $_ })
$headless = $words -contains 'headless'
$turns = if ($words -contains 'once') { 'before', 'after' } else { 'before', 'after', 'after', 'before' }
$all = [regex]::Matches((Get-Content (Join-Path $root 'dual-screensaver\core\SettingsModel.cpp') -Raw), '(?m)^\s*\{ "([a-z0-9-]+)", ') |
    ForEach-Object { $_.Groups[1].Value }
$savers = @($words | Where-Object { $_ -notin 'headless', 'once' })
$unknown = @($savers | Where-Object { $_ -notin $all })
if ($unknown) { Stop-WithMessage "Unknown saver: $($unknown -join ', ')" }
if (-not $savers) { $savers = $all }

$exes = @{ before = Get-Build $Before; after = Get-Build $After }
$kind = if ($headless) { 'headless' } else { 'live' }
# Names and places of the figures in a line of benchmark_report.txt.
$columns = if ($headless) {
    [ordered]@{ 'Draw ms' = 0; 'P95 ms' = 1; '30fps %' = 3; 'Peak30 %' = 4 }
} else {
    [ordered]@{ 'App %' = 3; 'Main %' = 4; 'App 1s' = 5; 'Main 1s' = 6; 'App .2s' = 7; 'Copy %' = 13 }
}
$pattern = if ($headless) { '^ \d\d  .{30}(.*)$' } else { '^[a-z0-9-]+ +([\d.].*)$' }

$hashes = foreach ($side in 'before', 'after') { (Get-FileHash $exes[$side]).Hash.Substring(0, 8) }
$partial = Join-Path $bench "$kind-$($hashes -join '-').partial.csv"
$rows = @(if (Test-Path $partial) { Import-Csv $partial })

$work = Join-Path $bench 'run'
New-Item -ItemType Directory -Force $work | Out-Null
$missing = @(foreach ($saver in $savers) {
    for ($turn = 0; $turn -lt $turns.Count; ++$turn) {
        if (-not ($rows | Where-Object { $_.Saver -eq $saver -and $_.Turn -eq $turn })) { [pscustomobject]@{ Saver = $saver; Turn = $turn } }
    }
})
if ($missing -and -not $headless) {
    Write-Host ("==> {0} live runs on every monitor, about {1:0} min. Leave mouse and keyboard alone." -f $missing.Count, ($missing.Count * 11 / 60)) -ForegroundColor Yellow
}
foreach ($run in $missing) {
    $side = $turns[$run.Turn]
    $arguments = if ($headless) { "--benchmark long $($run.Saver)" } else { "--benchmark live $($run.Saver)" }
    $process = Start-Process $exes[$side] $arguments -WorkingDirectory $work -WindowStyle Hidden -Wait -PassThru
    $report = @(Get-Content (Join-Path $work 'benchmark_report.txt'))
    if ($process.ExitCode -ne 0) { Stop-WithMessage "$($run.Saver): $($report[-1]) Run the same command again to go on." }
    $line = $report | Where-Object { $_ -match $pattern } | Select-Object -First 1
    if (-not $line) { Stop-WithMessage "No figures for $($run.Saver) in the report of the '$side' build." }
    $figures = [regex]::Matches(($line -replace $pattern, '$1'), '[\d.]+') | ForEach-Object { $_.Value }
    $row = [ordered]@{ Saver = $run.Saver; Turn = $run.Turn; Side = $side }
    foreach ($name in $columns.Keys) {
        $value = [double]::Parse($figures[$columns[$name]], [cultureinfo]::InvariantCulture)
        # Transparent savers were copied in the phase before this one until the two were joined.
        if ($name -eq 'Copy %') { $value += [double]::Parse($figures[12], [cultureinfo]::InvariantCulture) }
        $row[$name] = $value.ToString('0.00', [cultureinfo]::InvariantCulture)
    }
    $rows += [pscustomobject]$row
    $rows | Export-Csv $partial -NoTypeInformation
}

function Get-Mean($Rows, [string]$Column) {
    ($Rows | ForEach-Object { [double]::Parse($_.$Column, [cultureinfo]::InvariantCulture) } | Measure-Object -Average).Average
}
$rows = @($rows | Where-Object { $_.Saver -in $savers -and [int]$_.Turn -lt $turns.Count })
$first = @($columns.Keys)[0]
$table = foreach ($saver in $savers + 'AVERAGE') {
    $own = if ($saver -eq 'AVERAGE') { $rows } else { @($rows | Where-Object Saver -eq $saver) }
    $old = $own | Where-Object Side -eq 'before'
    $new = $own | Where-Object Side -eq 'after'
    $line = [ordered]@{ Saver = $saver }
    foreach ($name in $columns.Keys) {
        $line["$name before"] = (Get-Mean $old $name).ToString('0.00', [cultureinfo]::InvariantCulture)
        $line["$name after"] = (Get-Mean $new $name).ToString('0.00', [cultureinfo]::InvariantCulture)
    }
    $was = Get-Mean $old $first
    $line['Change'] = if ($was -gt 0) { ((Get-Mean $new $first) / $was - 1).ToString('+0%;-0%;0%', [cultureinfo]::InvariantCulture) } else { '-' }
    [pscustomobject]$line
}

$name = Join-Path $results ("{0}-{1}" -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $kind)
$text = "Before: $Before`r`nAfter:  $After`r`n$kind, $($turns.Count / 2) turn(s) each. 'Change' is of '$first'.`r`n" +
    ($table | Format-Table -Property * -AutoSize | Out-String -Width 250)
$text | Set-Content "$name.txt"
$table | Export-Csv "$name.csv" -NoTypeInformation
$rows | Export-Csv "$name-runs.csv" -NoTypeInformation
if (Test-Path $partial) { Remove-Item $partial }
Write-Host $text
Write-Host "Saved: $name.txt, .csv and -runs.csv" -ForegroundColor Green
