# Notice

The MIT licence in [LICENSE](LICENSE) covers what is ours in this repository:
the host, the setup scripts and the documentation. It does not cover the game.

*Peggle Deluxe* is © 2007 PopCap Games (Electronic Arts), and is not ours to
license. Its executable, `main.pak`, music, `bass.dll` (un4seen) and
`j2k-codec.dll` are not in this repository and are excluded by `.gitignore`.

- You need your own copy of the game (the Steam release) to use any of this.
  Setup copies your install into `game/`; the pipeline reads it from there.
- Setup takes the game out of its PopCap DRM wrapper on your machine, into
  `work/Peggle.exe`. That file, the catalog and the lifted C (`work/`,
  `src/recomp/gen/`) are derived from PopCap's binary: they carry whatever
  licence it carries, not this one, and are never committed or shared.
- The screenshots in `docs/screenshots/` are of the recompiled game running.
