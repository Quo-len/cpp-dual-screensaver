# Installs, updates, switches and uninstalls DualSaver and checks files, registry, task and processes after each step.
# It changes the system it runs on, so it refuses to run outside of Windows Sandbox and CI.
param(
    [Parameter(Mandatory)][string]$Setup,
    [Parameter(Mandatory)][string]$Older # the same Setup with a lower version
)
$ErrorActionPreference = 'Stop'
if (-not $env:CI -and $env:USERNAME -ne 'WDAGUtilityAccount') {
    Write-Host 'This test changes the system. Run it in Windows Sandbox or CI.' -ForegroundColor Red
    exit 2
}

$app = "$env:LOCALAPPDATA\Programs\DualSaver"
$exe = "$app\DualSaver.exe"
$startMenu = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\DualSaver.lnk"
$desktopKey = 'HKCU:\Control Panel\Desktop'
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E0B7C52-8D0B-4E55-9B7E-2C1F4B0D5A91}_is1'
$otherSaver = "$env:SystemRoot\System32\Mystify.scr"
if (-not (Test-Path $otherSaver)) { $otherSaver = "$env:SystemRoot\System32\scrnsave.scr" }
$script:failures = 0

function Check([string]$what, [bool]$ok) {
    Write-Host ("  {0} {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $what)
    if (-not $ok) { $script:failures++ }
}
function Invoke-Program([string]$file, [string]$arguments) {
    $process = Start-Process $file $arguments -PassThru
    if (-not $process.WaitForExit(120000)) { $process.Kill(); return -1 }
    return $process.ExitCode
}
function Install([string]$file, [string]$options) {
    Check "setup exits with 0 ($options)" ((Invoke-Program $file "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART $options") -eq 0)
}
function Uninstall([string]$options) {
    Invoke-Program "$app\unins000.exe" "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART $options" | Out-Null
    # The uninstaller goes on in a copy of itself after this process has ended.
    for ($i = 0; $i -lt 60 -and (Test-Path $app); $i++) { Start-Sleep -Milliseconds 500 }
}
function Get-Selected { (Get-ItemProperty $desktopKey).'SCRNSAVE.EXE' }
function Set-Selected([string]$file) {
    if ($file) { Set-ItemProperty $desktopKey 'SCRNSAVE.EXE' $file }
    else { Remove-ItemProperty $desktopKey 'SCRNSAVE.EXE' -ErrorAction SilentlyContinue }
}
function Get-Task { Get-ScheduledTask -TaskName DualSaver -ErrorAction SilentlyContinue }
function Get-Running { Get-Process DualSaver -ErrorAction SilentlyContinue }

function Test-TaskMode([int]$minutes) {
    $task = Get-Task
    Check 'task exists and starts the installed app' ($task -and $task.Actions[0].Execute -eq $exe -and $task.Actions[0].Arguments -eq '/idle')
    Check "task has $minutes minutes" ($task -and [Xml.XmlConvert]::ToTimeSpan($task.Settings.IdleSettings.IdleDuration).TotalMinutes -eq $minutes)
    Check 'task runs on battery and has no time limit' ($task -and -not $task.Settings.DisallowStartIfOnBatteries -and $task.Settings.ExecutionTimeLimit -eq 'PT0S')
    Check 'no screensaver is selected' (-not (Get-Selected))
    Check 'status reports the task' ((Invoke-Program $exe '/status') -eq 2000 + $minutes)
}
function Test-ScreensaverMode([int]$minutes) {
    Check 'no task' (-not (Get-Task))
    $selected = Get-Selected
    Check "selected screensaver is ours ($selected)" ($selected -and (Get-Item $selected).FullName -and (Split-Path (Get-Item $selected).FullName) -eq (Get-Item $app).FullName)
    Check "starts after $minutes minutes" ((Get-ItemProperty $desktopKey).ScreenSaveTimeOut -eq $minutes * 60)
    Check 'status reports the screensaver' ((Invoke-Program $exe '/status') -eq 1000 + $minutes)
}
function Test-Gone([string]$selected) {
    Check 'no files' (-not (Test-Path $app))
    Check 'no task' (-not (Get-Task))
    Check 'no process' (-not (Get-Running))
    Check 'no Start menu entry' (-not (Test-Path $startMenu))
    Check 'no entry in Windows Apps' (-not (Test-Path $uninstallKey))
    Check "selected screensaver is '$selected'" ("$(Get-Selected)" -eq $selected)
}

Write-Host 'Fresh install as screensaver, nothing selected before'
Set-Selected ''
Install $Older ''
Test-ScreensaverMode 5
Check 'Start menu entry' (Test-Path $startMenu)
Check 'entry in Windows Apps' ((Get-ItemProperty $uninstallKey).DisplayVersion -eq '0.0.1')
Check 'nothing runs afterwards' (-not (Get-Running))

Write-Host 'Update while the saver runs: settings and choice stay'
Invoke-Program $exe '/activate screensaver 9' | Out-Null
Set-ItemProperty HKCU:\Software\DualSaver TestSetting 42
Start-Process $exe '/s pong'
Start-Sleep 3
Check 'the saver runs' ([bool](Get-Running))
Install $Setup ''
Test-ScreensaverMode 9
Check 'newer version' ((Get-ItemProperty $uninstallKey).DisplayVersion -ne '0.0.1')
Check 'setting kept' ((Get-ItemProperty HKCU:\Software\DualSaver).TestSetting -eq 42)
Check 'nothing runs afterwards' (-not (Get-Running))

Write-Host 'Switch to the task and back, change the minutes'
Check 'exit code' ((Invoke-Program $exe '/activate task 12') -eq 0)
Test-TaskMode 12
Invoke-Program $exe '/activate task 90' | Out-Null
Test-TaskMode 90
Invoke-Program $exe '/activate screensaver' | Out-Null
Test-ScreensaverMode 90

Write-Host 'Uninstall keeps the settings'
Uninstall ''
Test-Gone ''
Check 'settings kept' ((Get-ItemProperty HKCU:\Software\DualSaver).TestSetting -eq 42)
Remove-Item HKCU:\Software\DualSaver -Recurse

Write-Host 'Install as task over another screensaver, update, task deleted by hand, uninstall'
Set-Selected $otherSaver
Install $Older '/START=task /MINUTES=7'
Test-TaskMode 7
Install $Setup ''
Test-TaskMode 7
Unregister-ScheduledTask DualSaver -Confirm:$false
Check 'status is off without the task' ((Invoke-Program $exe '/status') -lt 1000)
Install $Setup ''
Check 'an update does not bring the task back' (-not (Get-Task))
Check 'the earlier screensaver is selected again' ((Get-Selected) -eq $otherSaver)
Invoke-Program $exe '/activate task 7' | Out-Null
Test-TaskMode 7
Uninstall ''
Test-Gone $otherSaver

Write-Host 'Another screensaver picked later stays'
Set-Selected ''
Install $Setup '/START=screensaver'
Set-Selected $otherSaver
Uninstall ''
Test-Gone $otherSaver

Write-Host 'The task of the old README recipe is replaced and its minutes kept'
Set-Selected ''
Remove-Item HKCU:\Software\DualSaver -Recurse -ErrorAction SilentlyContinue
$action = New-ScheduledTaskAction -Execute 'C:\Tools\DualScreenSaver.exe' -Argument '/s'
Register-ScheduledTask DualSaver -Action $action -Settings (New-ScheduledTaskSettingsSet -IdleDuration (New-TimeSpan -Minutes 75)) | Out-Null
Install $Setup ''
Test-TaskMode 75
Uninstall ''
Test-Gone ''

Write-Host 'A task of this name that is not ours stays'
Register-ScheduledTask DualSaver -Action (New-ScheduledTaskAction -Execute 'notepad.exe') | Out-Null
Install $Setup '/START=task'
Check 'not replaced' ((Get-Task).Actions[0].Execute -eq 'notepad.exe')
Uninstall ''
Check 'not deleted' ([bool](Get-Task))
Unregister-ScheduledTask DualSaver -Confirm:$false

Write-Host 'Uninstall while the settings window is open'
Install $Setup '/START=off'
Check 'nothing is set up' (-not (Get-Task) -and -not (Get-Selected))
Start-Process $exe
Start-Sleep 3
Check 'the settings are open' ([bool](Get-Running))
Uninstall ''
Test-Gone ''

if ($script:failures) { Write-Host "$script:failures checks failed" -ForegroundColor Red; exit 1 }
Write-Host 'All installer checks passed' -ForegroundColor Green
exit 0
