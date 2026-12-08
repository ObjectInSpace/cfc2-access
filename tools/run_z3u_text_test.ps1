$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$gcc = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\gcc.exe"
New-Item -ItemType Directory -Force -Path "$root\build\test" | Out-Null
# Alpha 3 text-record decoding against the print sites' own literals.
& $gcc -O2 -Wall -Wextra -Werror -o "$root\build\test\test_z3u_text.exe" `
    "$root\tools\test_z3u_text.c" "$root\src\z3u_text.c" "$root\src\packed_text.c" "$root\src\game_text.c" "$root\src\text_channel.c" "$root\src\mod_text.c" `
    "$root\src\text_capture.c" "$root\src\memsafe.c" -lcabinet
if ($LASTEXITCODE -ne 0) { throw 'Alpha 3 text test build failed' }
Push-Location $root
try {
    & "$root\build\test\test_z3u_text.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Alpha 3 text test FAILED' }
} finally { Pop-Location }
