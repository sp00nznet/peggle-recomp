# A Nintendo 3DS port: what it would need

Not built. This note is the survey for one. Peggle is a strong candidate: it is
2D, and it is aimed with a pointer, which is the stylus's job.

## The picture

- **The interface.** The game draws an 800x600 frame. With "3D acceleration"
  off (`Is3D` 0), SexyApp renders with its own software blitters into a
  DirectDraw surface. The renderer the port must provide is then a small
  DirectDraw 7:
  - `DirectDrawCreateEx`, `SetCooperativeLevel` and `CreateClipper`;
  - `CreateSurface` (system-memory surfaces);
  - `Lock`, `Unlock`, `Blt` (the dirty rectangles to the primary),
    `GetSurfaceDesc` and `QueryInterface` (v7 and v1 surfaces);
  - display-mode queries.

  No Direct3D is needed: the D3D7 path is the optional "3D acceleration".
- **The screens.** 800x600 at 0.4 is 320x240: the whole board fits the bottom
  screen, with the stylus aiming at the point it touches (touch x / 0.4 → the
  game's mouse). The top screen (400x240) can show the same frame, letterboxed,
  or a 1:1 window around the ball, the way win311-recomp shows 1:1 around the
  pointer. Pegs are about 20 pixels wide at 800x600, so 8 at 0.4: small but
  readable.

## The data

| | Size |
|---|---|
| `main.pak` | 11.1 MB: JPEG 2000 5.9 MB (217 files), OGG 2.4 MB (76), JPEG 1.1 MB, GIF 0.9 MB, data 0.3 MB, PNG 0.3 MB |
| `music/` | 2.9 MB: `PeggleBeats.mo3` 2.6 MB, two OGG |
| Decoded images (GIF, JPEG and PNG only) | 12.1 megapixels: 46 MB at 32 bits, 23 MB at 16. The JPEG 2000 files (the stage backgrounds) come on top |
| The WAV cache the game makes | 22 MB |

Nights' `main.pak` is 17.9 MB (30 Mpx of GIF/JPEG/PNG), Extreme's 10.2 MB.

## Memory

On the PC the recompiled game's process holds 200 MB private, with every
resource group loaded; that includes the host, Direct3D 11 and the 26 MB
executable. A New 3DS gives an application up to about 124 MB (178 MB in
extended mode); an old 3DS gives 64 MB. So:
- **New 3DS only.**
- Convert the images at build time: downscale to 0.4 (6x fewer pixels),
  16-bit, and decode the JPEG 2000 backgrounds then, so `j2k-codec.dll` is not
  needed on the 3DS.
- Never build the WAV cache: decode the OGG sounds when loading, or convert
  them at build time to 22 kHz mono.
- Keep only the current resource groups loaded; SexyApp already loads and frees
  by group.

## Sound: BASS's role

`bass.dll` is loaded with `LoadLibrary` and found entry by entry with
`GetProcAddress`, about 40 `BASS_*` functions:
- samples (`BASS_SampleLoad`, `BASS_SampleGetChannel`);
- streams (`BASS_StreamCreateFile`: the two OGG songs);
- MOD music (`BASS_MusicLoad`: `PeggleBeats.mo3`);
- channels (play, stop, attributes, slides, position, sync, FX).

That interface is the port's seam: a host implementation of those functions
over `ndsp`. The MO3 needs a tracker player (libopenmpt reads MO3), or it is
rendered to OGG at build time.

## The code

The lift is portable C, but the host is not: native32 is MSVC x86 inline
assembly over the real Win32 DLLs. A 3DS build needs:
- **The lifted C on pcrecomp's portable runtime** (flat guest memory, as
  rogue-recomp's and win311-recomp's 3DS builds use).
- **A Win32 layer for the 250 or so imports**: kernel32 (files, heap,
  threads, critical sections), user32 (the window and its messages, which
  become the touch screen's), gdi32 (font metrics only), advapi32 (the
  registry, a file), winmm (`timeGetTime`), ole32/oleaut32 (stubs), and
  wsock32/wininet (stubs: the update check). This is most of the work.
- **The C++ exceptions and SEH** that eh32/seh32 give native32, in portable
  form.
- **Threads**: SexyApp loads resources on a second thread.

The CPU is the open question. The game updates at 100 Hz, and the PC build at
/O2 reaches that cap with time to spare. A New 3DS's 804 MHz ARM11 running
lifted x86 is likely to fall short. Measure a portable build on the PC first
(lifted C without native32's bridge), and expect to run the logic at a lower
rate or to lift with the 3DS's optimiser in mind.

## Order of work

1. A portable host on the PC (SDL2): the Win32 layer, DirectDraw in software,
   BASS on SDL audio. That also gives Linux and macOS.
2. Build-time asset conversion (images to 0.4 and 16-bit, JPEG 2000 decoded,
   sounds to 22 kHz).
3. The 3DS build on that host, following rogue-recomp's `src/port3ds.c` and
   `tools/build3ds.sh`, with the stylus as the mouse.
