# Prism v0.18.4

Speech library, MPL-2.0, <https://github.com/ethindp/prism>.

`prism.h` and `prism_version.h` are unmodified copies of `include/` from the
release asset `prism-windows-x64.zip`
([v0.18.4](https://github.com/ethindp/prism/releases/tag/v0.18.4)),
SHA-256 `623ab4d0efb00d0cd278ed9e6c79c96b60951d285bf2ba8524ce4b718d003520`.
`NOTICE` and `LICENSES/` come from the same archive and ship with the mod.

`prism.dll` is that archive's `dynamic/release/bin/prism.dll`, unmodified,
SHA-256 `adbe41d4c01435b3093c57b72c3e337394348d7c40ec4d22b98d9e29cc149697`.
It imports only Windows system DLLs. `src/speech.c` loads it at run time from
the game folder and accepts only version 0.18.x, because `PrismConfig` is
returned by value and must match this header's layout.

Prism speaks to NVDA, JAWS, ZDSR and other screen readers itself, with
braille through `prism_backend_output`, and falls back to OneCore or SAPI.
It replaced UniversalSpeech, `nvdaControllerClient.dll` and `ZDSRAPI.dll`
(user, 2026-12-07).
