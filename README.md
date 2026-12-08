# CFC2 Access

Screen reader accessibility mod for **Capcom Fighting Collection 2** (Steam
appid 2400430). Speaks menu and gameplay state through your screen reader
(NVDA, JAWS, ZDSR and others), with braille, or through a Windows voice when
no screen reader is running.

Version 1.1 supports the collection's menus and all eight games: Capcom vs.
SNK, Capcom vs. SNK 2, Capcom Fighting Evolution, Street Fighter Alpha 3,
Project Justice, Plasma Sword, Power Stone and Power Stone 2.

## What's new in 1.1

- Speech goes through the Prism library, which reaches NVDA, JAWS, ZDSR and
  other screen readers directly, with braille, or a Windows voice. The mod now
  needs two DLLs (see Install).
- Menu item descriptions are read in all 14 of the collection's languages,
  not only English.
- Button icons the game names itself (the attack buttons, punch, kick,
  confirm, cancel, start, special move) are spoken in the game's own word for
  your language.
- Move-list legends in Japanese, Korean, Chinese, Russian and Arabic are now
  read; before, they were skipped.
- Special-move motions are spelled out as directions, in your language:
  "down, down-forward, forward" instead of "quarter circle forward", and
  "charge back". Two motions that used to name the wrong directions are
  corrected.
- Keyboard and controller labels are read as the game prints them: the select
  button is "Back", the sticks are LSB, RSB, LS/RS and LS, Start is "Start",
  and the arrow keys use the game's own direction names.
- The title screen's "press to start" prompt is spoken, once.
- The first launch after installing is ready to read menus in about 15
  seconds instead of about 30; later launches in about a second and a half.
- A smaller, leaner mod: story text transcribed from pictures is stored
  compressed, and development logging is removed.
- CFC2 Access is free and open source, under the GNU General Public
  License, version 3 (see Licence).

## Install

1. Copy **both DLLs** from this release into the game's install directory:
   `Steam\steamapps\common\CAPCOM FIGHTING COLLECTION 2\`
2. Launch the game via Steam as normal.

The two files are `dinput8.dll` (the mod itself) and `prism.dll` (the speech
library). Without `prism.dll` the mod is silent. Nothing else needs
installing, and there is nothing to switch on: every feature below is active
as soon as the game starts. The licence files (`LICENSE.txt`,
`THIRD_PARTY_NOTICES.md` and the `licenses` folder) are included for
reference and do not need copying.

If you installed an earlier version, `UniversalSpeech.dll`,
`nvdaControllerClient.dll`, `ZDSRAPI.dll` and the two UniversalSpeech licence
files are no longer used and can be deleted from the game folder, as can any
`cfc2_audio.on` or `cfc2_guitext.on` files.

If speech sounds wrong, see `CFC2Access.log` in the game directory: it names
the speech output in use, and warns if a Windows voice is speaking while
NVDA is running.

## In-match audio (CVS2, CVS1, Capcom Fighting Evolution, Street Fighter Alpha 3, Project Justice, Plasma Sword)

Everything during a match is an audio cue; speech is used only on character
select. Each player has a persistent beacon whose stereo position follows the
fighter across the screen, and the two beacons are told apart by how fast they
pluck — so they stay distinct even when both fighters are near the centre.
Health and super are continuous tones, low and hollow for health, soft and
high for super. The round clock ticks at 30, 15 and each of the last five
seconds. The same cues and keys work in every supported game.

### Volume keys

Each cue family has its own level, so anything in the way can be turned down
without touching the rest:

- **F5** health
- **F6** super meter
- **F7** beacons
- **F8** clock tick

The key steps the level **up**, shift+key steps it **down**, and both wrap
around 0 / 25 / 50 / 75 / 100. Everything starts at 100, so **one press
mutes**. The new level is spoken, and it is saved to `cfc2_audio.ini` next to
the game, so it survives a restart.

P1 and P2 share one level per cue — they are the same cue heard from two
sides, and turning one down would make the stereo position lie about which
side is which.

## Power Stone and Power Stone 2

The arena games work differently. There are no fighter beacons (the game's
own footsteps already place the fighters). Instead, the things lying in the
arena ping from where they are, faster and louder the nearer they are to
your fighter: power stones a bell, food a soft falling "bloop", items a clear
blip, things to throw a low quieter thud, each kind of item at its own
pitch. Health and stones are tones as in the other games, and the clock
ticks.

When anyone picks something up, it is spoken: "Falcon, food". The games have
no item names as text, so the kind is said: power stone, food, treasure,
something to throw, or item.

In Power Stone 2 every fighter's health and stones are heard, the CPU's too.
Each fighter has its own sound (steady, fluttering, warbling or growling) and
its tones come from where it is on screen.

Nothing off screen makes a sound, since nothing there can be picked up, hit
or hit you.

With **Stage Selection: Manual** in Power Stone 2's EX Settings, the stage
select is a place you walk around: on landing, the five stages are spoken
with their directions ("Stage: 1, left. Stage: 2, ahead left. ..."), each
plays its own plain tone as you walk, faster as you near it, and the one
chosen is spoken. The stages
have no names in the game's text, so they are numbered 1 to 5, left to right.

### Power Stone keys

- **F9** cycles pickup announcements: every fighter, players only, off.
- **Shift+F9** turns off-screen sounds on (at the screen edge they lie
  beyond) or off.

Both are spoken and saved to `cfc2_audio.ini`.

## Status

- MTFramework shell (menus, options, move lists): working, including each
  game's EX Settings page.
- CVS2 in-game: working — character, groove, ratio and stage select speech,
  health and super gauges, position beacons, and the round clock. Character
  names are the collection's own and follow its game-version setting, so
  Balrog, Vega and M.Bison are named as the Japanese or US version names
  them. Match start and new fighters are
  announced; in Training these say "Player 1" and "Player 2", since the game
  gives no sign of which side you control.
- CVS1 in-game: character select speaks each highlighted character by name.
  In a match: health tones, position beacons, pitch rising and falling
  through a jump, and silence on pause, all tested in play; the power gauge
  tone and clock ticks are not yet confirmed in play. The groove screen
  ("Capcom Groove" / "SNK Groove"), the speed menu after character select
  ("Normal" / "Turbo") and the order screen ("Ryu first") are spoken. In
  Versus and Training, the stage select ("Suzaku Castle"), team ratio, each
  character's ratio, groove and character grid are spoken too.
  On-screen system text is spoken, except the "Free Play" credit display.
  Not yet: a pitch change for crouching or being knocked down.
- Capcom Fighting Evolution in-game: character select speaks each
  highlighted name, and in Versus and Training the stage select speaks each
  stage ("Hong Kong"). Match audio has the same cues as CVS2. On-screen
  system text is spoken.
- Street Fighter Alpha 3 in-game: character, ism and speed select are
  spoken, and with Mode Select on in EX Settings, the mode ("Classical
  mode"). Match audio has the same cues, and the opening screens, pre-fight
  story and on-screen system text are spoken. The pre-fight story is also
  read in the Japanese version. This works with the game's **Additional
  Characters** setting on or off; with it on, Eagle, Maki, Yun and Ingrid are
  named on the select screen.
- Project Justice in-game: the Story and Free menus, the school list,
  character select (Free, Versus and Training, both players) and the
  story's teammate choice are spoken. Match audio
  has the same health and position cues, with the guts gauge on the super
  tone (five levels); there is no clock tick, since the game has its own
  clock sounds. The beacons' stereo position comes from the game's own
  camera, so it stays right as the camera moves. Story mode is read aloud in
  English or Japanese: each school's opening narration, then every line of
  dialogue with the speaker's name ("Kurow: Greetings, ..."). The game draws
  this text as pictures, so all of it was transcribed from the game's own
  data. Skipping the opening stops its narration. The coin and credit text
  is spoken too.
- Plasma Sword in-game: character select is spoken, with the collection's
  own names for every fighter, including Kaede and Rai-on. Holding left or
  right makes the game shuffle randomly; that stays silent and the fighter
  it stops on is spoken. Match audio has the health and position cues, the
  three-level plasma gauge on the super tone, and the clock ticks. The
  beacons' stereo position comes from the game's own camera, so it follows
  side steps and camera turns. In this game Player 1 starts on the right of
  the screen, and the beacons say so.
- CVS2 text: win quotes, story pages, credits and on-screen prompts are
  spoken, including the Japanese version's, and the **`` ` ``** key (the key
  left of 1) reads the current text again, in every supported game. In the
  menus it repeats the last thing the mod said.
- Languages: the mod's own words ("3 of 6", select screens, volume keys)
  follow the language set in the collection's options, in all 14 of its
  languages. Words the collection already translates are taken from its own
  text; the rest are the mod's translations, so please report any that read
  wrongly. Fighter, groove and stage names stay as the games name them.
- Power Stone in-game: character select and the Versus stage select are
  spoken; health, stone and clock cues; pickups ping. Works in Arcade,
  Versus and Training, English and Japanese. Pickups are announced, and
  nothing off screen sounds.
- Power Stone 2 in-game: character select is spoken; health and stone tones
  for all four fighters, the clock, pickup pings, pickup announcements, and
  the walk-around stage select. Arcade, Versus and Training, English and
  Japanese, checked in play.

## Licence

CFC2 Access is free software under the GNU General Public License, version 3
(`LICENSE.txt`). You may use, share and change it; if you share a changed
version, you must share its source under the same licence. It comes with no
warranty. The source code is at <https://github.com/ObjectInSpace/cfc2-access>.
The bundled Prism speech library and the code built into the mod are under
their own licences, listed with their authors in `THIRD_PARTY_NOTICES.md`.

This is an unofficial fan mod. It is not made, endorsed or supported by
Capcom.
