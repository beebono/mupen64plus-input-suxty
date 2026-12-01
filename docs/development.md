# Development

## Layout and how it works

- **Call order** (ui-console): `M64CMD_ROM_OPEN`, `PluginStartup` of every plugin, `CoreAttachPlugin` x4 (gfx, audio, input = `InitiateControllers`, rsp), `M64CMD_EXECUTE`
  (the plugins' `RomOpen`, then the emulation thread = the thread that called EXECUTE), `RomClosed`, detach, `PluginShutdown`. suxty installs its video extension from `PluginStartup`
  (before any video plugin calls `VidExt_*`) and loads the game's settings in `InitiateControllers` (the ROM is open then; the video plugin has not opened it).
- **Video hook.** `CoreOverrideVidExt()` makes suxty own the SDL2 window, the GL context and the buffer swap. The game renders in its own context; the menu draws in a **second GL context on the same window**,
  so the video plugin's GL state is never touched. Every swap polls the pad state; when the combo fires, suxty reads back the frame about to be shown, pauses the core (`M64CMD_PAUSE`) and runs the menu as a nested
  loop inside that swap call (own event pumping, presenting at about 60 Hz), then resumes. No second thread, no locking (see `src/session.h`). Toasts and the fast-forward badge are drawn over the finished frame just before the swap. While fast-forward is on, a frame that arrives
  less than one display refresh after the last swap is not presented (the swap is consumed), so a driver that ignores swap
  interval 0 (mali fbdev) cannot hold the game at the refresh rate; when it ends every frame is swapped again.
  With foir, fast-forward also pins foir's FrameSkip (`optif_foir_ff_frameskip`: 1 frame in 2 up to 200 %, 1 in 3 at 300 %, else 1 in 4)
  and restores the configured value when it ends.
- **Input.** `GetKeys()` runs on the same thread: `SDL_JoystickUpdate`, then the hotkey filter (`src/inputfilter.c`: the hotkey button or the open menu makes the pad neutral for the game, and a button pressed in that time stays hidden until released),
  then the N64 mapping (`src/padmap.c`, `src/remap.c`). No SDL function is intercepted.
- **Saves.** `src/states.c` slot file names; `src/filewatch.c` inotify watch (with a stat fallback); `src/autosave.c` validation, backups and the start check; `src/session.c` ties them to the core commands.
- **Signals.** `src/signals.c` (sigaction with `SA_RESTART`, handlers only set `sig_atomic_t` flags, `sigs_poll` decides what a flag means given the menu / quit / busy state) and `session.c` (acts on it from the swap, inside the menu loop too).
  Installed at `PluginStartup` and again from the first controller poll or frame, because spruce's core installs its own `SIGUSR1` handler in `main_run` after the plugins start; `PluginShutdown` sets both to `SIG_IGN` so nothing points into the unloaded library.
  `M64P_AUTOLOAD` is claimed (and unset) in `PluginStartup`, before the core's `getenv`. See [saves.md](saves.md#signals-and-resuming).
- **Video / audio plugin options.** `src/optif.c` discovery, option layering and storage, shared by foir (`g_foir`, `[foir]`) and altru (`g_altru`, `[audio]`); `src/menu_av.c` the Audio Options and Video Options pages, both generated from the plugin's descriptor table;
  `src/foir_suxty.h` and `src/altru_suxty.h` are copies of the plugins' interface headers (ABI 1; another ABI counts as "not there"). Their layouts must match `src/optif.h`, which `optif.c` asserts at compile time.
- **UI.** `src/ui.c`, `src/gl.c`, `src/uinav.c`: a small own-drawn immediate-mode widget set with grid-aware D-pad focus navigation; SDL2 and GLES only, scaling from 320x240 to 1280x720 and beyond. `uinav.c` and `uitext.c` (text formatting) are pure functions with their own tests.
  Two bitmap faces (8x16 for items, 12x24 for hints and status lines) come from `tools/gen_font.py`; panels have four standard widths with a vertical margin of h/24, long pages scroll, and the status line of a scrolling page always has two lines so the panel does not jump.
  A toast made while the menu is open appears in the status line (at least 2.5 s); outside the menu toasts float over the game.
- The shared object exports only the plugin API (`-fvisibility=hidden`, `-Bsymbolic`, `--exclude-libs,ALL`), so it can neither interpose nor be interposed. GL / GLES entry points are resolved at run time through `SDL_GL_GetProcAddress`; SDL2 is the only library dependency.
- Menu and hotkey combos are evaluated once per presented frame, so a game that stops presenting frames cannot be quit with the hotkey.

## Building and tests

```sh
cd projects/unix
make all                 # -> mupen64plus-input-suxty.so
make check               # unit tests (ASan / UBSan), needs zlib headers for the test only
make install PREFIX=... # to $(PREFIX)/lib/mupen64plus (or PLUGINDIR=)
```

`make check` covers the N64 mapping model (D-pad swap, C-Face shift, Soft Tilt), the config layers and old-config migration, menu grid navigation, menu text formatting (status-line wrapping, Test Controller cells, capture message),
the double-press quit logic, the signal flags and `M64P_AUTOLOAD` handling, foir and altru discovery and option layering against fakes (`tools/fake_foir.c`, `tools/fake_altru.c`), and the auto-save validation, backup rotation, start check and inotify watcher.

Cross builds: `tools/build-aarch64.sh [dir with libSDL2-2.0.so.0]`, or pass `CROSS_COMPILE=aarch64-linux-gnu- POSTFIX=-aarch64 SDL_CFLAGS=... SDL_LDLIBS=...`.

## Debug scripting (headless tests)

Environment variables, read once when the game starts:

| Variable | Meaning |
|---|---|
| `SUXTY_DEBUG_SCRIPT` | e.g. `wait650,menu,wait3,down,a,shot,quit` |
| `SUXTY_DEBUG_SHOT_PREFIX` | where `shot` writes PNGs (`prefix-1.png`, ...) |
| `SUXTY_DEBUG_OPEN_AFTER` | open the menu after N presented frames |
| `SUXTY_VERBOSE` / `SUXTY_LOG_KEYS` | verbose log / log every change of `GetKeys()` |
| `SUXTY_KEYBOARD` | also accept the keyboard in the menu (desktop) |
| `SUXTY_RECORD` | write every change of player 1's pad to this file as `poll:keys:0` (hex BUTTONS, before the VRU list hides anything; poll = player 1's `GetKeys` count), the VRU's Z as `poll:keys:3`, and each VRU call as a `#` line |
| `SUXTY_PLAY` | feed such a recording back as player 1's pad, poll by poll (no pad needed): a session recorded on a handheld replays headless on the desktop |
| `SUXTY_VOICE_DIR` | where the voice data is (`en-us/` and `game-en.dict`); default `voice/` in the core's data directory or next to the executable |
| `SUXTY_VOICE_FEED` | replace the microphone with `<dir>/<n>.raw` for the n-th utterance (16 kHz mono s16), for headless tests |
| `SUXTY_GL` | `es` / `compat` / `plugin`: force the GL context profile |

Tokens (comma or space separated) run one per tick (a presented game frame, or a menu frame while the menu is open): `waitN`, `menu`, `shot`, `quit` (like the menu's Quit), `kill`, `stat` (log frame counter and clock),
the buttons `up down left right a b x y l r start select`, combos (`select+r`), `holdN:select+y`, `holdN@K:b` (a hold that also takes a shot on tick K), `cap:button:3` / `cap:hat:0:up` / `cap:axis:2+` (answer the remap capture prompt),
`pjsave:N` / `pjzip:N` (write a Project64 state with the core), and `probe:a+b+cup+shift+tilt+sx60+sy-80` / `probe:off` (what the Test Controller page shows, for layout checks).

```sh
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy SUXTY_DEBUG_SHOT_PREFIX=/tmp/shot \
SUXTY_DEBUG_SCRIPT="wait650,menu,wait3,down,down,down,down,a,wait3,a,wait3,shot,quit" \
mupen64plus --configdir /tmp/cfg --gfx mupen64plus-rdp-foir.so --input ./mupen64plus-input-suxty.so ... game.z64
```

## Test tools (`tools/`)

Not built by the Makefile; the build line is in each file's header.

- `vpad.c`: scripted virtual gamepad (Linux uinput) for rigs where nobody can press buttons.
- `padinfo.c`: prints what SDL reports for every joystick and logs raw input changes; used to bring suxty up on a new handheld CFW.
- `testinput/testinput.c`: a stock-like input plugin that logs everything SDL shows it (the hotkey filter must leave no activity in the log while the hotkey is held); `TESTINPUT_WRAP` wraps the stock input plugin and logs the N64 state it produces.
- `testgfx/testgfx.c`: a tiny video plugin that draws a triangle and prints "TESTGFX: GL STATE CORRUPTED" if the menu ever disturbs the plugin's GL state.
- `gen_font.py`: regenerates `src/font_data.c` from DejaVu Sans Mono Bold.
- `gen_vru_voice.py`: regenerates the microphone mode's word data (`data/voice/game-en.dict`, `src/vru_phrases_en.c`): cmudict pronunciations where it has every word, the rest (Pokemon names, ...) pronounced from the game's VRU codes through a code -> phone table it learns from the others.
- `gen_psx_rename.sh`: regenerates `src/voice/psx-rename.h` (the `psx_` prefix on PocketSphinx's globals) from a build of `ext/pocketsphinx`.
- `test_voice.c` (`make test_voice`): runs `src/voice.c` over recorded utterances in order and prints what it heard; with an empty config directory it shows the first-utterances warm-up.
- `gen_vru_words.py`: regenerates `src/vru_words_en.c` (the English VRU word labels) from gopher64's `vru.rs`; `vru_words_extra.txt` adds the words it lacks and `vru_groups_en.txt` (ours) sets the rows of the list: order, the ways to say one choice, categories.

## Wording rules

Labels are in title case (Chicago style): page titles, rows and options, values ("On" / "Off", "Hold" / "Toggle", "Auto", "None"), dialog buttons, footer hints ("A Select   B Back"), section headings ("↓ Applies at the Next Launch ↓")
and carousel cards. Articles, short conjunctions and short prepositions stay lowercase unless first or last ("Reset to Default Mapping", "Apply To"); both parts of a hyphenated word are capitalised ("Auto-Save", "Fast-Forward").
Names and acronyms stay as they are (FOIR, PJ64, N64, D-pad, C-Face, FF, L1 / R1, St), and so does the game's title. Sentences (status-line help, notices, prompts such as "Reset the game?", instruction footers such as
"Hold the combo, then release", and parenthetical notes under a question such as "(and its backups)") are in sentence case. The fast-forward badge stays `>> MAX`.

## Known gaps

- The paks offered are the core's Memory Pak and the Rumble Pak; no Transfer Pak, no keyboard / mouse input for the game.
- Only OpenGL / GLES video plugins (no Vulkan render mode). Rice was checked on ROCKNIX and spruce; on ROCKNIX it logs "GL error while capturing the game frame" once (the menu still opens and draws).
- Each N64 input has one source; there is no octagonal gate or sensitivity curve.
- The core's and other plugins' options are not editable in the menu.
