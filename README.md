# Peggle Deluxe — Static Recompilation

Static recompilation of **Peggle Deluxe** (PopCap Games, 2007), the Steam
release, from its shipping Win32 executable to native C. PopCap's own game
code and its SexyApp framework are lifted function by function on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s native32 host and run as a
32-bit Windows program. It's not an emulator, and not a reimplementation.

Steam's `Peggle.exe` is PopCap's DRM launcher with the game inside it. Setup
takes the game out on your machine (pcrecomp's `tools/drm/popcapdrm.py`): the
file that comes out is PopCap's own, still carrying their valid signature.

![Stage 1-1](docs/screenshots/stage-1-1-shot.jpg)

## What the remaster adds

- **Its own window**: pcrecomp's shared presenter (Direct3D 11). It is
  resizable and remembers its place, and the 800x600 picture is scaled to any
  size, sharp on high-DPI screens. F11 or Alt+Enter gives borderless
  fullscreen on the window's monitor.
- **Scaling** (F12): sharp-bilinear by default, smooth, CRT, nearest, or whole
  multiples only. F9 switches the colour between natural and vivid.
- **A settings menu** (F10, or a right-click on the bars), kept in
  `peggle.ini` beside the program.
- **An Xbox controller**: the left stick aims from the launcher toward where it
  points, A shoots, the bumpers nudge the aim, the right stick moves a pointer
  for the menus, and Start is Esc.
- **Its own settings and profiles**: the registry settings go to a sandbox, and
  profiles and scores go to `saves\`. Your original Peggle's settings and
  profiles are never touched.

`--classic` gives the original window, exactly as the game draws it.

## Getting Started

You need **your own copy** of *Peggle Deluxe* from Steam (app 3480).
- Nothing from the game is in this repository or downloaded for you.
- Everything is built on your machine from your copy.
- Setup finds the game in your Steam libraries by itself.

### The installer

1. Download `Peggle-Recomp-Installer-windows-x64.exe` from the
   [latest release](https://github.com/sp00nznet/peggle-recomp/releases). It isn't
   signed: if Windows SmartScreen asks, click **More info**, **Run anyway**.
2. It finds Peggle Deluxe in your Steam libraries (or choose its folder), then
   **Build**. It downloads this repository and pcrecomp, installs Python, Git
   and the Visual Studio Build Tools if they are missing, and runs the setup
   script below with a progress bar. The first build takes 10 to 30 minutes.
3. Click **Play**.

It is [recomp-launcher](https://github.com/sp00nznet/recomp-launcher) with
this repository's `launcher/launcher.json`; nothing of the game is in it.

### The setup script

1. Download this repository (the green **Code** button, then **Download ZIP**)
   and unzip it somewhere with 3 GB free.
2. Double-click **`Setup.cmd`**.
3. Play with **`Peggle (recomp).cmd`** in that folder.

The script:
- asks before installing anything that is missing: Python 3 with `pefile` and
  `capstone`, Git, and the Visual Studio 2022 Build Tools (about 3 GB);
- finds the game, copies it into `game\`, and takes the game out of its
  wrapper into `work\Peggle.exe`;
- catalogs and lifts it (about two minutes), then builds (10 to 30 minutes the
  first time).

A rerun skips the finished steps. `Setup.cmd -Game "D:\Games\Peggle Deluxe"`
points it at a folder; `-Force` does everything again.

Windows only for now: native32 is x86 inline assembly over Windows' own
DirectDraw. `setup.sh` says so.

### Step by step

Prerequisites: Windows 10 or 11; Python 3.8+ with `pip install pefile capstone`;
Visual Studio 2022 (or its Build Tools) with *Desktop development with C++*
(the x86 tools, CMake and Ninja come with it); Git.

```
git clone https://github.com/sp00nznet/pcrecomp ..\pcrecomp
xcopy /e /i "C:\...\steamapps\common\Peggle Deluxe" game
py -3 ..\pcrecomp\tools\drm\popcapdrm.py game\Peggle.exe work\Peggle.exe
py -3 ..\pcrecomp\tools\disasm\disasm32.py work\Peggle.exe -o work\functions.json
py -3 run_lift.py
set CMAKE_ARGS=-DPCRECOMP_GEN_OPT=ON
build.cmd
build\peggle.exe --run --game game --exe work\Peggle.exe --saves saves
```

What each step prints:
- popcapdrm: `game at 0x1C51A2, 0x2B7530 bytes, signed -> work\Peggle.exe`
- disasm32: `Functions: 18397`, `Byte coverage: ... (97.0% of code range)`
- run_lift: `18398 functions in the dispatch table, lift errors 0`

Trip-ups:
- `py` and `python` can be different Pythons; use the one that has `pefile`.
- The Microsoft Store's `python` alias opens the Store instead of running.
- A PATH that changed needs a new window.
- `build.cmd` needs Visual Studio's *x86* tools: it runs `vcvarsall amd64_x86`.
- Without `-DPCRECOMP_GEN_OPT=ON` the lifted C is compiled unoptimised: it
  builds much faster and runs at about 33 frames a second instead of 100.
- The optimised lift relies on signed arithmetic wrapping: pcrecomp (#229) passes
  `-fwrapv` to clang and gcc. Visual Studio's `cl` has no such switch; its /O2
  build (what setup makes) draws the title correctly at 100 frames a second.

## Usage

```
build\peggle.exe --run --game game --exe work\Peggle.exe --saves saves
                 [--fullscreen|--windowed] [--scale sharp|smooth|crt|nearest|integer]
                 [--classic] [--no-pad] [--sound]
```

| Key | |
|---|---|
| F10, right-click on the bars | settings: scaling, colour, fullscreen (the pad: `pad=0` in `peggle.ini`, or `--no-pad`) |
| F11, Alt+Enter | borderless fullscreen and back |
| F12 / F9 | scaling / colour |
| mouse, wheel | aim and shoot; the wheel fine-tunes the aim (the game's own) |

The command line also has test switches (`--headless`, `--shot S FILE.bmp`,
`--record FILE.mp4`, `--click X,Y@S`, `--key VK@S`, `--close S`, `--stats`,
`--watchdog S`); `peggle.exe --help` lists them. Runs without `--sound` are
muted.

## Status

**v0.1.0, playable on Windows.**

| | |
|---|---|
| Game | `Peggle.exe` from the Steam release (wrapper 2007-08-10, game 2007-07-16) |
| Lifted to C | 18,398 functions, 0 errors (97.0% of the code catalogued) |
| Reaches | the title, a new profile (saved, and greeted on the next start), the main menu, Adventure, stage 1-1 played |
| Speed | 100 frames a second (the game's cap) with the C optimised |
| Checked with | real mouse and keyboard on a test VM (netlab), and scripted runs |
| Not checked yet | sound by ear, the pad on a real controller, past stage 1-1 |

Peggle Nights and Peggle Extreme come out of the same wrapper and lift with
the same pipeline, to 0 errors (22,356 and 18,371 functions). Neither has a
host yet ([ROADMAP.md](ROADMAP.md)).

## Screenshots

Captured from the recompiled game on a test VM, driven with real mouse input.

| | |
|---|---|
| ![Title](docs/screenshots/title.jpg) | ![The Peggle Institute](docs/screenshots/profile.jpg) |
| ![The main menu, a saved profile](docs/screenshots/main-menu.jpg) | ![Bjorn's introduction](docs/screenshots/bjorn-intro.jpg) |
| ![Stage 1-1](docs/screenshots/stage-1-1.jpg) | ![Stage 1-1, a shot](docs/screenshots/stage-1-1-shot.jpg) |
| ![F11: borderless fullscreen](docs/screenshots/fullscreen-f11.jpg) | ![F12: CRT scaling](docs/screenshots/scaling-crt.jpg) |

## Documentation

- [docs/survey.md](docs/survey.md): the binary, the compiler, the framework,
  the renderer, sound, input, saves, the DRM, and how the game was brought up
- [docs/3ds.md](docs/3ds.md): what a Nintendo 3DS port would need
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md), [NOTICE.md](NOTICE.md)

Built on pcrecomp; the toolkit changes this game needed are pcrecomp #226, #227 and #229.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). Peggle is © PopCap
Games / Electronic Arts. None of its files, and nothing generated from them,
is in this repository ([NOTICE.md](NOTICE.md)).
