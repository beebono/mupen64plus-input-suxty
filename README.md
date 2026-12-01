# mupen64plus-input-suxty

A gamepad-only, in-game menu for Mupen64Plus on retro handhelds, built as an ordinary Mupen64Plus **input plugin**
(`mupen64plus-input-suxty.so`). Press a button combo while a game runs and a menu opens over the dimmed last frame:
save states, reset, controller remapping, a few options and quit, with no keyboard, mouse or config file to edit.

suxty is not a launcher, a ROM browser or a front-end. Your front-end and your video, RSP and audio plugins stay yours:
you only name this plugin as the input plugin. It works with the stock `mupen64plus` / `mupen64plus-ui-console` and with the
patched builds that CFWs ship, and needs only SDL2 (the one the front-end already uses) and the core.

## Previews

<img src="suxty-menu.png" width="49%"> <img src="suxty-settings.png" width="49%">
<img src="suxty-carousel.png" width="49%"> <img src="suxty-controls.png" width="49%">

## What it gives you

- **Save states.** A slot carousel (Save, Load, Delete) with each slot's last-saved time. Slots that exist only as Project64
  states are shown (tagged "PJ64") and can be loaded. Every save is confirmed with "Saved", or reported if it was not written.
- **Reset and quit.** Soft reset (like the console's button), hard reset (power cycle) and Quit, each with a confirmation.
- **Controller remapping.** Per pad model and per game: any physical control to any N64 input, a D-pad / stick swap
  ("D-pad Acts As"), a **C-Face Shift** hold button (the face buttons act as C buttons), a **Soft Tilt** hold button (half stick),
  stick deadzone and range, a Test Controller page, and per-player pad choice (players 1-4).
- **Hotkeys** (hold Select by default): quick-save, quick-load, next / previous slot, fast-forward (hold or toggle, with a speed
  setting) and quit. All of them are reassignable. While the hotkey button is held the game sees a neutral controller.
- **Volume** slider for the core's audio volume (hidden if the core cannot report it; with altru it is a row of Audio Options).
- **Opt-in auto-save on quit** to a separate auto slot, with rotated backups and a start-up check that restores the last good
  one if a write was cut short.
- **Per-game profiles.** Every setting has a global value and may have its own value for one game ("Apply To: All Games /
  This Game", "Save Game Profile").
- **Video Options**, when the video plugin is `mupen64plus-rdp-foir`: widescreen, smoothing, frame skip and the
  other foir options, live where foir allows it. With any other video plugin this page is not there.
- **Audio Options**, when the audio plugin is `mupen64plus-audio-altru`: volume, fast-forward audio, sync, resampler,
  buffer size and the other altru options, live where altru allows it. With any other audio plugin this page is not there.
- **Voice (VRU)** for Hey You, Pikachu!, Pikachuu Genki de Chuu and Densha de Go! 64: port 4 is the Voice Recognition
  Unit. Hold Z to talk as on the real controller; when the game listens, a list of the words it accepts right now
  opens, the D-pad picks one and releasing Z says it ("Nothing" says nothing). The ways to say one thing share a row,
  and situations and things (Greeting, Games, Food, Pokemon, ...) are rows of their own: Right opens a row's choices in
  a box beside it, Left closes it. The most useful words (Hey!, OK, No, Pikachu) come first. English words come with
  names (tools/vru_groups_en.txt sets the rows), Japanese ones in romaji with their spelling variants on one row.
  With a microphone, Settings > Voice adds speech (English games): **Both** (default) moves the list to the word you
  say while you hold Z, so release says it unless you moved the list yourself; **Mic** answers only what it heard
  (or nothing, when no word fits clearly); **Pad** is the list alone. Recognition is PocketSphinx with a grammar of the
  words the game listens for, pronounced from the game's own codes; it needs the `voice/` folder (6.4 MB) next to the
  binary or in the core's data directory, and learns the microphone over the first few phrases.

## Using it

Name the plugin as the input plugin, for example:

```sh
mupen64plus --gfx mupen64plus-rdp-foir.so --rsp mupen64plus-rsp-hle.so --audio mupen64plus-audio-sdl.so \
            --input /path/to/mupen64plus-input-suxty.so  game.z64
```

The plugin can live anywhere. Setup for ROCKNIX and spruce is in [docs/launchers.md](docs/launchers.md).

**Select + Start** opens and closes the menu (configurable; Select + Start always works as a recovery combo).

| Button | In the menu |
|---|---|
| D-pad / left stick | Move; Left / Right changes sliders, choices and the slot |
| A | Confirm (on a mapping row: capture a control) |
| B | Back / close |
| X | Clear a mapping or hotkey; in "This Game" scope, reset a row to the global value |
| L / R | Scroll the save-slot carousel |

The main menu is a grid: **Save | Load**, the slot to use, **Resume | Reset**, **Settings | Quit**. **Settings** has Controls, Video Options
(with foir), Audio Options (with altru), Hotkeys, Volume (without altru), Auto-Save, Confirm Quit, Fast-Forward, FF Speed, Controller Pak, Dim, Notices, Apply To, and Save Game Profile.

Default hotkeys (hold **Select**):

| Combo | Action |
|---|---|
| R / L | Quick-save / quick-load the current slot |
| Right / Left | Next / previous slot |
| Y | Fast-forward |
| B | Quit (pressed twice within 2 s while "Confirm Quit" is on) |

suxty loads nothing by itself, except for spruce's `M64P_AUTOLOAD` (below). To continue where you quit with auto-save on, start the game through your front-end with
`--savestate "<savedir>/<state name>.auto.st"` (see [docs/saves.md](docs/saves.md)).

On **spruce**, suxty also answers the Game Switcher and the "Emulator menu" button: `SIGUSR2` opens / closes the menu, `SIGUSR1` writes the auto-save and quits, and `M64P_AUTOLOAD=1` resumes from it
(see [docs/launchers.md](docs/launchers.md); `handle_signals = false` in `suxty.cfg` turns this off).

## Status

Pre-alpha. Verified on x86_64 (headless, stock ui-console), on the **RG35XX SP** (spruce's patched mupen64plus, foir and Rice) and on the
**RK3566 / ROCKNIX** handheld (stock mupen64plus 2.5.9, foir and Rice). Known limitations:

- The paks offered are the core's Memory Pak and the Rumble Pak (no Transfer Pak; no keyboard or mouse input for the game).
- Only OpenGL / GLES video plugins work (no Vulkan render mode).
- Menu and hotkey combos are sampled once per presented frame.
- The core's and the other plugins' options are not editable here; use your front-end for those.

More in [docs/saves.md](docs/saves.md) and [docs/development.md](docs/development.md).

## More documentation

- [docs/launchers.md](docs/launchers.md): launch lines and setup for stock ui-console, ROCKNIX and spruce, where files are written.
- [docs/configuration.md](docs/configuration.md): `suxty.cfg` and per-game files, layering, keys and defaults, hotkey and lock-out rules, upgrading.
- [docs/saves.md](docs/saves.md): how saving, loading and auto-save work, the auto-save safety net, Video and Audio Options storage.
- [docs/development.md](docs/development.md): architecture, tests, debug scripting and screenshot harness, wording rules.

## Building

```sh
make -C projects/unix all     # -> mupen64plus-input-suxty.so (SDL2 headers and the Mupen64Plus core API headers; APIDIR=... if not found)
make -C projects/unix check   # unit tests under ASan / UBSan
tools/build-aarch64.sh <dir with the device's libSDL2-2.0.so.0>   # aarch64 cross build
```

## License

suxty's own code is **GPLv2 or later**, matching the Mupen64Plus core (`LICENSE`). The English VRU word labels come from
gopher64 under GPLv3, so the built plugin is under **GPLv3**; see [NOTICE.md](NOTICE.md).

The menu font bitmaps in `src/font_data.c` are rasterised from DejaVu Sans Mono Bold (Bitstream Vera licence).
