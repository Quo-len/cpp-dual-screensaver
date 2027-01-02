# Packs the Release build into dist/DualSaver-Windows-portable.zip. The DualSaver.ini next to the program is what
# makes it keep its settings there, see PortableSettings.h.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$folder = Join-Path $root 'dist\DualSaver'

New-Item -ItemType Directory -Force $folder | Out-Null
Copy-Item "$root\dual-screensaver\x64\Release\DualScreenSaver.exe" "$folder\DualSaver.exe"
Copy-Item "$root\README.md" $folder
Set-Content "$folder\DualSaver.ini" '# Settings of the portable DualSaver' -Encoding Ascii
Compress-Archive -Path $folder -DestinationPath "$root\dist\DualSaver-Windows-portable.zip" -Force
Remove-Item $folder -Recurse
