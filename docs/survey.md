# The survey, and how the game was brought up

## The files

The Steam release, app 3480, `steamapps/common/Peggle Deluxe/`:

| File | What |
|---|---|
| `Peggle.exe` (4.7 MB) | PopCap's DRM launcher, with the game appended to it |
| `main.pak` (11.1 MB) | the data: PopCap's pak (every byte XOR 0xF7), 906 files |
| `bass.dll`, `j2k-codec.dll` | un4seen's BASS (sound), a JPEG 2000 decoder |
| `music/` | `PeggleBeats.mo3` (2.6 MB), `opening.ogg`, `odetojoy.ogg` |
| `properties/partner.xml` (+ `.sig`) | the partner settings, signed: Steam, `RegistryKey` `Steam\Peggle`, `MarketingMode` `Stage3` |
| `drm/` | the launcher's screens (images, fonts, a Lua script) |

## The DRM

`Peggle.exe` is **not** SteamStub: it has no `.bind` section, and its `.text`
has normal entropy. It is PopCap's own launcher, `DRMProtectRun2` by its PDB
path (`c:\rmtest\pc\_base\util\DRMProtectRun2.pdb`), built 2007-08-10:

- MSVC 8, the old Steam2 API (`Steam.dll`: `SteamStartup`,
  `SteamIsAppSubscribed`), the trial and purchase screens from `drm/`.
- Its image ends at 0x1C5000. An overlay starts there with the marker
  `!popcapdrmprotect!`, and 0x1A2 bytes later comes the game: a complete,
  unencrypted PE32 (0x2B7530 bytes) with its own Authenticode signature.

pcrecomp's `tools/drm/popcapdrm.py` (#227) writes that inner image out
unchanged. `Get-AuthenticodeSignature` says the result is **Valid**, signed by
PopCap Games, so it is byte for byte what PopCap built. Setup does this on the
user's machine, from the user's own install. The unwrapped file stays in the
git-ignored `work\` and is never committed or shared.

The game still looks for its launcher. Its DRM client (0x431B10) talks over
registered window messages:
- it broadcasts `PopCapDrm_IPC(pid, its window)`;
- the launcher answers `PopCapDrm_IPC_Response(pid, the launcher's window)`;
- the game then asks `PopCapDRM_QueryData(4)`: is this copy registered?

Unanswered, the game treats itself as unregistered. With `MarketingMode` `Stage3`, that locks Adventure
from its third stage (0x405C60), as the free trial did. The Steam launcher
answers "registered" for an account that owns the game, and the host's
`launcher.c` answers the same.

Peggle Nights (3540) and Peggle Extreme (3483) use the same wrapper, marker and
offset. Their games come out signed and valid too.

## The game

| | |
|---|---|
| Built | 2007-07-16 (PE timestamp 0x469B8AA5), base 0x00400000, 1.8 MB of code |
| Compiler | Visual C++ 2005 (linker 8.0, build 50727), the CRT linked in, C++ exceptions (FuncInfo magic 0x19930522) |
| Framework | PopCap Framework (SexyApp) 1.x: `SexyAppBase`, `SexyApp`, `LuaApp`, `DRMApp`, `DDInterface`, `D3DInterface`, demo record/play, Lua widgets, `PropertiesParser` with signed `partner.xml` |
| Renderer | DirectDraw 7 (`LoadLibrary("ddraw.dll")`, `DirectDrawCreateEx`), with Direct3D 7 HAL for "3D acceleration" (the `Is3D` setting; `d3d8.dll` is loaded only to test the card). 800x600. Windowed: a primary with a clipper and an 800x600 back buffer, dirty rectangles blitted through the `IDirectDrawSurface` it queries from its `IDirectDrawSurface7`. Fullscreen: 800x600 exclusive. SexyApp's own software blitters when 3D is off |
| Sound | BASS, loaded at run time (`.\bass.dll`, about 40 `BASS_*` functions): samples, OGG streams, the MO3 music. Its sounds are decoded once into a WAV cache (`cached\sounds`, 22 MB) |
| Images | PNG, JPEG, GIF, and JPEG 2000 through `j2k-codec.dll` |
| Input | window messages (mouse, wheel for fine aim, keys), plus `GetCursorPos` each frame. No DirectInput, no joystick |
| Settings | the registry, `HKCU\Software\Steam\Peggle` (`ScreenMode`, `Is3D`, volumes, ...); `Test3D` holds the card test's results |
| Saves | `<common AppData>\Steam\Peggle\userdata`: `users.dat`, `userN.dat`, stats, high scores, replays (`*.peg*`) |

## The recomp's choices

- **The lift**: disasm32 finds 18,397 functions (97.0% byte coverage). drive32
  lifts 18,398 into the dispatch table with 0 errors and 10 unimplemented
  instructions, all in data that decodes as code (`daa`, `sti`, `ljmp`...).
- **The settings** go to native32's registry sandbox
  (`HKCU\Software\pcrecomp\sandbox\peggle-recomp\HKCU\Software\Steam\Peggle`).
  The first run is windowed (`ScreenMode` 0); the original starts fullscreen.
- **The saves**: the host answers `SHGetFolderPath(CSIDL_COMMON_APPDATA)` with
  `saves\`. Asked of the real shell32 inside the sandbox, the call failed with
  0x80070002, and the game built its paths from an unfilled buffer, so nothing
  was ever saved. To keep your old profiles, copy
  `C:\ProgramData\Steam\Peggle\userdata` into `saves\Steam\Peggle\`.
- **The command line** the game sees is its own (`native32_set_command_line`):
  SexyApp refuses a switch it does not know.

## Bring-up, wall by wall

| Wall | Fix |
|---|---|
| "Invalid command line parameter: --run" | the guest gets its own command line |
| The window stayed white, 0 frames presented | `DirectDrawCreateEx` came through `GetProcAddress` and got the real function; native32 now answers with its shim (pcrecomp #226) |
| Still 0 frames | the primary is made through `IDirectDraw7` but blitted through `IDirectDrawSurface`; native32 now hooks the interfaces queried from the primary (#226) |
| The presenter showed stale pixels at the picture's edges | SexyApp blits only dirty rectangles; the host mirrors them (`native32_on_present_take` gets the source rectangle, #226) |
| Profiles never saved | `SHGetFolderPath` (above) |
| Typed names came out doubled | the harness posted `WM_CHAR` as well as `WM_KEYDOWN`; the game's own `TranslateMessage` makes the char |

The first load takes about 20 s with the C optimised, longer the first time,
when the WAV cache is built. During the load, `j2k-codec.dll` calls back into
the game about 180,000 times to read its streams, and each callback is a
native-to-lifted transition.
