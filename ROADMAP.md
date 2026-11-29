# Roadmap

## Next

- **Play it through.** Only Adventure 1-1 has been played. Next: every master's stage,
  the powers (Super Guide, multiball, Spooky Ball, Zen Shot...), Quick Play, Duel, the trophies
  and replays.
- **Sound by ear.** Every test run so far was muted. BASS is native and loads, but music and
  effects have not been listened to.
- **The pad on a real controller.** The mapping is written (`remaster.c`) and untested on
  hardware: the test VMs have no controller.
- **Setup from a clean folder** on a machine with Visual Studio, timed. The unwrap, catalog
  and lift steps and the Steam search are checked; the local MSVC build at /O2 is not.
- **The load.** About 20 s, much of it in `j2k-codec.dll` calling back into the game 180,000
  times. Native callbacks into lifted code could be cheaper, or the backgrounds decoded once.

## Later

- **Peggle Nights and Peggle Extreme.** Same wrapper, same framework; both lift with this
  pipeline to 0 errors (22,356 and 18,371 functions). Each needs its own host (build
  stamps, the window class, its `partner.xml`); most of `host.c`, `launcher.c` and
  `remaster.c` carry over.
- **Mute in the F10 menu** (the presenter's `mute` hook).
- **Linux and macOS**, through a portable host rather than native32 (docs/3ds.md, step 1).

## Out of scope for now

- **Widescreen or a higher resolution.** The board, the launcher, the side meters and every
  dialog are laid out for a fixed 800x600 (`Application requests 800 x 600 [4:3]`), and the
  physics play in those coordinates. More pixels come from the presenter's scaling, not
  from the game. A wider view would only show empty bezel.
- **The 3DS.** Surveyed in [docs/3ds.md](docs/3ds.md): it needs a portable Win32 layer first.
