# Changelog

All notable changes. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [Unreleased]

## [0.1.0] - 2026-12-04

### Added

- Peggle Deluxe (the Steam release) recompiled on pcrecomp's native32: `work/Peggle.exe`, the
  game taken out of its PopCap DRM wrapper (pcrecomp #227), lifts with drive32 to 18,398
  functions with 0 errors. The host answers the DRM client the way the Steam launcher does
  for an owned copy.
- It plays: the title, a new profile, Bjorn's introduction and Adventure 1-1, checked with
  real mouse and keyboard input on a test VM. 100 frames a second with the C optimised.
- The remaster (`--classic` leaves it out): pcrecomp's shared presenter (resizable window,
  F11, F10, F12 scalings, F9 colour, `peggle.ini`); an Xbox controller (the left stick aims,
  A shoots, the right stick is a pointer, Start is Esc); settings in a registry sandbox and
  profiles in `saves\`, apart from the original's.
- Test switches: `--headless`, `--shot`, `--record`, `--click`, `--key`, `--move`, `--close`,
  `--stats`, `--watchdog`, `--native-trace-at`, `--args`.
- `Setup.cmd` / `tools/setup.ps1` (finds the game in the Steam libraries, unwraps, catalogs,
  lifts, builds, makes the shortcut), `setup.sh` (Windows only for now), `launcher/launcher.json`
  and the installer workflow (an installer on every push to `main`, a release file on a `v*` tag).
- Setup checked the way the launcher runs it (`RECOMP_LAUNCHER=1`, `-Yes`, `-Game`) from a fresh
  clone on a test VM with Visual Studio's Build Tools: 6 minutes; the MSVC /O2 build reaches the
  title at 99 frames a second.
- `docs/survey.md` (the binary, the DRM, the bring-up) and `docs/3ds.md` (a 3DS port's needs).

- `--shot` and `--record` show the window's picture (the dirty rectangles mirrored), in `--classic` too.

Needs pcrecomp with #226 (native32's DirectDraw for SexyApp), #227 (`popcapdrm.py`) and #229
(`-fwrapv` for the optimised generated C: without it clang posterizes the alpha blends).
