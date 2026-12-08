# Build and run the menu-cursor self-test.
#
# Purely offline: it drives the shipping detour body with synthetic arguments,
# so no game launch is spent on it. See tools/test_menu_cursor.c.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$gcc = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\gcc.exe"
if (-not (Test-Path $gcc)) { throw "GCC not found at $gcc" }

$out = "$root\build\test"
New-Item -ItemType Directory -Force -Path $out | Out-Null

$minhookSrc = @(
    "$root\libs\minhook\src\hook.c",
    "$root\libs\minhook\src\buffer.c",
    "$root\libs\minhook\src\trampoline.c",
    "$root\libs\minhook\src\hde\hde64.c"
)

# ⚠ menu_cursor now stamps the focus recorder (gt_note_focus_move) and
# menu_speak speaks the focused row's caption, so this suite needs gui_text,
# gui_markup and prompt_id linked in too. A shared-header change that leaves a
# runner UN-BUILDABLE looks exactly like a passing suite -- this one broke that
# way and was caught only by running every runner after the change.
# (memory: a-suite-that-cannot-build)
& $gcc -O2 -Wall -Wextra -Wclobbered -o "$out\test_menu_cursor.exe" `
    "$root\tools\test_menu_cursor.c" "$root\src\menu_cursor.c" `
    "$root\src\log.c" "$root\src\memsafe.c" `
    "$root\src\menu_speak.c" "$root\src\help_line.c" "$root\src\gmd_find.c" "$root\src\speech.c" `
    "$root\src\text_channel.c" "$root\src\mod_text.c" `
    "$root\src\move_list.c" `
    "$root\src\rom_table.c" `
    "$root\src\gui_text.c" "$root\src\gui_markup.c" "$root\src\prompt_id.c" `
    @minhookSrc `
    -I "$root\libs\minhook\include" -I "$root\libs\prism" `
    -luser32
if ($LASTEXITCODE -ne 0) { throw "test build failed" }

Push-Location $out
try { & "$out\test_menu_cursor.exe"; $code = $LASTEXITCODE } finally { Pop-Location }
exit $code
