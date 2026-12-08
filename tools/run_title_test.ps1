# The TITLE SCREEN path, end to end: the shipping setText detour, a planted
# message table, and what menu_speak_check_title() said, read from the log.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$gcc = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\gcc.exe"
if (-not (Test-Path $gcc)) { throw "GCC not found at $gcc" }
$out = "$root\build\test"
New-Item -ItemType Directory -Force $out | Out-Null
$mh = Get-ChildItem "$root\libs\minhook\src" -Recurse -Filter *.c | ForEach-Object { $_.FullName }

& $gcc -O2 -Wall -o "$out\t_title.exe" `
    "$root\tools\t_title_probe.c" `
    "$root\src\gui_text.c" "$root\src\menu_speak.c" "$root\src\help_line.c" "$root\src\gui_markup.c" `
    "$root\src\text_channel.c" "$root\src\mod_text.c" `
    "$root\src\move_list.c" `
    "$root\src\gmd_find.c" "$root\src\prompt_id.c" "$root\src\rom_table.c" `
    "$root\src\log.c" "$root\src\speech.c" "$root\src\menu_cursor.c" `
    "$root\src\memsafe.c" `
    @mh -I "$root\libs\minhook\include" -I "$root\libs\prism" -luser32
if ($LASTEXITCODE -ne 0) { throw "test build failed" }

Push-Location $out
try { & "$out\t_title.exe"; $code = $LASTEXITCODE } finally { Pop-Location }
exit $code
