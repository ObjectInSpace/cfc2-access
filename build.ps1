# Build and optionally deploy CFC2 Access.
# Usage:
#   .\build.ps1            # build only
#   .\build.ps1 -Deploy    # build + copy into the game folder
#   .\build.ps1 -Package 0.3.0   # build + build\cfc2-access-v0.3.0.zip
param([switch]$Deploy, [string]$Package)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$gameDir = 'C:\Program Files (x86)\Steam\steamapps\common\CAPCOM FIGHTING COLLECTION 2'
$gcc = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\gcc.exe"

if (-not (Test-Path $gcc)) { throw "GCC not found at $gcc" }

$minhookSrc = @(
    "$root\libs\minhook\src\hook.c",
    "$root\libs\minhook\src\buffer.c",
    "$root\libs\minhook\src\trampoline.c",
    "$root\libs\minhook\src\hde\hde64.c"
)

New-Item -ItemType Directory -Force -Path "$root\build" | Out-Null

# ⭐⭐ -Wclobbered EARNS ITS PLACE. This project uses setjmp/longjmp for its
# fault guard, and a non-volatile local modified between setjmp and the fault is
# INDETERMINATE afterwards. That exact omission crashed the process once (the
# "validated span" fast path in gmd_find.c), and was caught a second time before
# it ever ran only because a TEST runner happened to use this flag -- the
# shipping build had no such protection. It compiles clean under it today.
& $gcc -shared -O2 -Wall -Wextra -Wclobbered -municode `
    -o "$root\build\dinput8.dll" `
    "$root\src\dinput8_proxy.c" "$root\src\mod.c" "$root\src\speech.c" `
    "$root\src\log.c" "$root\src\image.c" "$root\src\gmd_find.c" `
    "$root\src\memsafe.c" `
    "$root\src\menu_cursor.c" "$root\src\menu_speak.c" "$root\src\help_line.c" "$root\src\help_line_hook.c" `
    "$root\src\rom_table.c" "$root\src\gui_text.c" `
    "$root\src\gui_markup.c" "$root\src\prompt_id.c" `
    "$root\src\move_list.c" `
    "$root\src\cvs1_select.c" "$root\src\cfj_select.c" "$root\src\z3u_select.c" "$root\src\mjus_select.c" "$root\src\mjus_frame.c" "$root\src\stg2_select.c" "$root\src\stg2_frame.c" "$root\src\pws1_select.c" "$root\src\pws1_frame.c" "$root\src\pws2_select.c" "$root\src\pws2_frame.c" "$root\src\pws_select_decode.c" "$root\src\pickup_cues.c" "$root\src\pickup_speech.c" "$root\src\mjus_text.c" "$root\src\mjus_story.c" "$root\src\cvs1_frame.c" "$root\src\cvs1_text.c" "$root\src\cfj_frame.c" "$root\src\z3u_frame.c" "$root\src\cfj_text.c" "$root\src\game_text.c" "$root\src\z3u_text.c" "$root\src\cvs2_select.c" "$root\src\cvs2_frame.c" "$root\src\cvs2_story.c" "$root\src\cvs2_text.c" `
    "$root\src\text_channel.c" "$root\src\text_capture.c" "$root\src\audio.c" "$root\src\packed_text.c" "$root\src\icon_text.c" `
    "$root\src\selection_channel.c" "$root\src\game_selection.c" "$root\src\game_session.c" `
    "$root\src\match_audio.c" "$root\src\transition_channel.c" "$root\src\mod_text.c" `
    @minhookSrc `
    -I "$root\libs\minhook\include" -I "$root\libs\prism" `
    -luser32 -lpsapi -lwinmm -lcabinet -s -static
if ($LASTEXITCODE -ne 0) { throw "Build failed" }
Write-Host "Built build\dinput8.dll"

# ⛔⛔ v0.3.0 shipped importing libgcc_s_seh-1.dll: players got "the executable
# cannot start because libgcc_s_seh-1.dll is missing". It worked here only
# because the WinLibs bin dir is on this machine's PATH. -static links the GCC
# runtime in; this check refuses any import that is not part of Windows itself.
$objdump = Join-Path (Split-Path $gcc) 'objdump.exe'
$imports = & $objdump -p "$root\build\dinput8.dll" |
    Select-String 'DLL Name:\s*(\S+)' | ForEach-Object { $_.Matches[0].Groups[1].Value }
$system = '^(kernel32|user32|winmm|psapi|cabinet|advapi32|ole32|ntdll|api-ms-win-.*)\.dll$'
$foreign = @($imports | Where-Object { $_ -notmatch $system })
if ($foreign.Count) { throw "dinput8.dll imports non-system DLL(s): $($foreign -join ', ')" }
Write-Host "Imports OK: $($imports -join ', ')"

# Picture-transcribed story text ships compressed (src/packed_text.h), never as
# readable strings: refuse a DLL in which any of these lines can be found as
# UTF-8 or UTF-16 -- e.g. a generator that went back to plain literals.
$dllBytes = [IO.File]::ReadAllBytes("$root\build\dinput8.dll")
$dllUtf8 = [Text.Encoding]::UTF8.GetString($dllBytes)
$dllWide = [Text.Encoding]::Unicode.GetString($dllBytes) + [Text.Encoding]::Unicode.GetString($dllBytes, 1, $dllBytes.Length - 1)
$plain = @('That is what I want to know',              # Project Justice, English
           'international relationship policies',
           ([string][char]0x79D8 + [char]0x5BC6 + [char]0x7D44 + [char]0x7E54))   # Alpha 3 Japanese
foreach ($p in $plain) {
    if ($dllUtf8.Contains($p) -or $dllWide.Contains($p)) { throw "dinput8.dll contains readable story text: '$p'" }
}
Write-Host "Story text compressed: OK"

# ⛔ v0.5.0 was 900 KB, 546 KB of it zeros: each game text reader's buffers
# sat inside a statically INITIALISED struct, and an initialised object is
# stored whole in the DLL. Buffers belong in zeroed statics (.bss, free on
# disk); see game_text.h. Real tables are tens of KB, so 128 KB of .data
# means a buffer has slipped back in.
$dataLine = & $objdump -h "$root\build\dinput8.dll" | Select-String '^\s*\d+\s+\.data\s+([0-9a-f]+)'
$dataSize = [Convert]::ToInt64($dataLine.Matches[0].Groups[1].Value, 16)
if ($dataSize -gt 128KB) { throw ".data is $([int]($dataSize / 1KB)) KB: a zero buffer is in an initialised static (see game_text.h)" }
Write-Host "Initialised data OK: $([int]($dataSize / 1KB)) KB"

# prism.dll is the speech library (libs\prism\SOURCE.md); speech.c loads it
# from the game folder. It speaks to NVDA, JAWS, ZDSR and others itself, so no
# screen reader client DLL ships beside it.
# ⚠ Deploy and Package share this ONE list. Both earlier release zips were
# packed by hand and each was missing something a player needed.
$payload = @("$root\build\dinput8.dll", "$root\libs\prism\prism.dll")

if ($Deploy) {
    if (-not (Test-Path $gameDir)) { throw "Game dir not found: $gameDir" }
    if (Get-Process CapcomFightingCollection2 -ErrorAction SilentlyContinue) {
        throw "The game is running; close it before deploying"
    }
    # The pre-Prism speech DLLs are left in place: nothing in the mod loads
    # them, but tools\*.py speak through nvdaControllerClient.dll there.
    foreach ($f in $payload) { Copy-Item $f $gameDir -Force }
    Write-Host "Deployed to $gameDir"
}

if ($Package) {
    # A release must be reproducible from a commit, so refuse a dirty tree.
    $dirty = git -C $root status --porcelain
    if ($dirty) { throw "Refusing to package: working tree has uncommitted changes" }
    $commit = git -C $root rev-parse --short HEAD
    $name = "cfc2-access-v$Package"
    $stage = "$root\build\$name"
    $zip = "$root\build\$name.zip"
    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    if (Test-Path $zip) { Remove-Item -Force $zip }
    New-Item -ItemType Directory -Path $stage | Out-Null
    foreach ($f in $payload) { Copy-Item $f $stage }
    Copy-Item "$root\README.md" $stage
    # Licence and attribution: the mod's EULA plus every bundled or linked
    # component's notice (MinHook and winpthreads are built into dinput8.dll;
    # Prism's own notice and the licences of what it incorporates go in
    # licenses\Prism).
    Copy-Item "$root\LICENSE" "$stage\LICENSE.txt"
    Copy-Item "$root\THIRD_PARTY_NOTICES.md" $stage
    Copy-Item "$root\licenses" $stage -Recurse
    New-Item -ItemType Directory -Path "$stage\licenses\Prism" | Out-Null
    Copy-Item "$root\libs\prism\NOTICE" "$stage\licenses\Prism\NOTICE.txt"
    Copy-Item "$root\libs\prism\LICENSES" "$stage\licenses\Prism" -Recurse
    Set-Content -Path "$stage\VERSION.txt" -Value "CFC2 Access v$Package, commit $commit"
    Compress-Archive -Path $stage -DestinationPath $zip
    Remove-Item -Recurse -Force $stage
    Write-Host "Packaged $zip (commit $commit)"
}
