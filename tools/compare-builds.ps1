# Shared by the scripts that compare two builds. Dot-source it after setting $ErrorActionPreference.
$root = Split-Path $PSScriptRoot -Parent
$bench = Join-Path $root 'build\bench'
New-Item -ItemType Directory -Force $bench | Out-Null

function Stop-WithMessage([string]$Text) {
    Write-Host $Text -ForegroundColor Red
    exit 1
}

# The .exe itself, or that of a commit, built once into build/bench/.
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

# The code names of all savers, or of those in $Names, which must exist.
function Get-Savers([string[]]$Names) {
    $all = [regex]::Matches((Get-Content (Join-Path $root 'dual-screensaver\core\SettingsModel.cpp') -Raw), '(?m)^\s*\{ "([a-z0-9-]+)", ') |
        ForEach-Object { $_.Groups[1].Value }
    $unknown = @($Names | Where-Object { $_ -and $_ -notin $all })
    if ($unknown) { Stop-WithMessage "Unknown saver: $($unknown -join ', ')" }
    if ($Names) { return $Names }
    return $all
}
