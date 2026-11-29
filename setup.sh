#!/bin/sh
# Linux and macOS: not possible yet. The host runs on pcrecomp's native32, which
# is Windows-only (x86 inline assembly, and the real DirectDraw, Direct3D 7,
# DirectSound and bass.dll the game calls). Wine is the likely route; untried.
# The Steam library search, the unwrap, the catalog and the lift are plain
# Python and would run here; the build and the game would not.
echo "The Peggle recomp builds and runs on Windows only for now: use Setup.cmd there." >&2
exit 1
