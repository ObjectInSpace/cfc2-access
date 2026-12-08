# Icon names read from the message table: src/icon_text.c against a planted
# table, plus a check that the generated source list is current.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$gcc = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\gcc.exe"
$out = "$root\build\test"
New-Item -ItemType Directory -Force -Path $out | Out-Null
& python -X utf8 "$root\tools\gen_icon_text.py" --check
if ($LASTEXITCODE -ne 0) { throw 'icon_text_table.h is stale' }
& $gcc -O2 -Wall -Wextra -o "$out\test_icon_text.exe" `
    "$root\tools\test_icon_text.c" "$root\src\icon_text.c" "$root\src\gui_markup.c" "$root\src\mod_text.c" `
    "$root\src\gmd_find.c" "$root\src\memsafe.c" "$root\src\log.c"
if ($LASTEXITCODE -ne 0) { throw 'icon text test build failed' }
Push-Location $out
try { & "$out\test_icon_text.exe"; $code = $LASTEXITCODE } finally { Pop-Location }
exit $code
