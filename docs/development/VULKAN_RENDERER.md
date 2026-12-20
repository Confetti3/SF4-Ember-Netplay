# Drawing the game through Vulkan (DXVK)

`SSFIV.exe` draws with Direct3D 9. [DXVK](https://github.com/doitsujin/dxvk)
(zlib licence) is a Direct3D 9 implementation on top of Vulkan, the one Proton
already uses for this game on Linux. With Settings, System, **Vulkan
(experimental)** on, Sidecar makes the game use DXVK on Windows too.

Rendering only: the game issues the same Direct3D 9 calls and only the library
that carries them out changes. The simulation, its 60 frames a second, saving
and restoring for rollback, input and the match with the other player do not
know which one draws, so netplay is unaffected and the two players may choose
differently. Ember's own frame pacing (the game's limiter, the pacing shift)
and its VSync-off rule stay in force under DXVK; the DXVK options that would
fight them are not kept (docs/design/DXVK_SETTINGS.md).

## How to turn it on

Settings, System, Vulkan: turn **Vulkan (experimental)** on and restart the
game. The Vulkan panel (with the GPU rows) and the Vulkan options panel
(frame pacing and picture) hold DXVK's options, greyed while Vulkan is off. `SF4E_VULKAN=1` turns it on too,
whatever the setting says (lab scripts). Every setting, where it is stored,
its values and how another program may change it: docs/design/DXVK_SETTINGS.md.

The log says which one draws:

```
Display: drawing through Vulkan (DXVK) v3.1.1 (C:\Users\...\AppData\Local\sf4e\dxvk\v3.1.1-ae112c5652bb\dxvk_d3d9.dll), 1 adapter(s)
```

or why it does not, for example:

```
Display: Vulkan is on but DXVK could not start (no Vulkan driver?); using the system's Direct3D 9
```

The menu then shows a notice once. DXVK keeps its own log, `SSFIV_d3d9.log`,
in the same folder as `sf4e.log` (`%APPDATA%\sf4e\logs`), unless
`DXVK_LOG_PATH` names another, so nothing is written to the game folder.

## Which DXVK

Sidecar.dll carries one DXVK build as a resource: the 32-bit `d3d9.dll` of
the release in `cmake/dxvk-pin.json`, built by `scripts/dxvk/build-dxvk.sh`
(d3d9 only, stripped) and checked against the pin's SHA-256 at configure time
(`cmake/sf4e_dxvk.cmake`). `build-current.ps1 -DxvkDll <path>` (or
`SF4E_DXVK_DLL`) passes it in; a build without it carries none, and the
setting then falls back to Direct3D 9 and says so. At the first start with
Vulkan on, Sidecar writes it to
`%LOCALAPPDATA%\sf4e\dxvk\<release>-<hash>\dxvk_d3d9.dll` and loads it from
there, and checks the copy against its own bytes at every later start.
`SF4E_DXVK_LIBRARY=<path>` loads another DXVK instead (lab runs).

It is a resource and not a package file because the oldest Stable updater
still in use (1.4.1) refuses package files it does not know
(`scripts/Packaging.ps1`). The licence rides in
`notices\THIRD_PARTY_LICENSES.txt` (`scripts/collect-notices.py`), from
`src/third_party/dxvk/LICENSE`.

The pin is v3.1.1. v3.2.1, the newest release, removed `dxvk.latencySleep`
and `dxvk.latencyTolerance`, which players' `dxvk.conf` files use.

## What Sidecar does

The game calls `Direct3DCreate9` once, from its import of `d3d9.dll`.
`sf4e::dxvk::Install` (`src/sf4e/sf4e__Dxvk.cxx`) detours that export.
Windows calls it too: the opening movie's DirectShow graph opens a Direct3D 9
of its own each time the movie plays (about every 15 s in the attract loop).
Steam's overlay hooks the export as well, so every call arrives from
`gameoverlayrenderer.dll`. The caller is the first frame on the call's stack
in `SSFIV.exe` or in a module in `System32` or `SysWOW64`, passing over hooks
(the overlay, Sidecar). Windows' callers get the system's Direct3D 9, so
Vulkan starts once, for the game. A stack that reaches neither (the x86 walk
ends early in code without frame pointers) gets DXVK only for the first call,
which is the game's at boot. The first call of each caller is logged with its
stack.
`fMain::ApplyStartupParams`, which runs before it, hands over the player's
setting; when it is off the system's function is called. When it is on, the
replacement writes Ember's `dxvk.conf`, sets DXVK's environment, loads DXVK
and returns its `IDirect3D9`; every later call the game makes (the device,
`Reset`, `Present`) then goes to DXVK through that object. Sidecar's own hooks
sit on the game's functions (`Reset`, `RunScene_Render`,
`BuildPresentParameters`, the frame limiter), not on Direct3D, and the overlay
draws through the device the game created, so they apply to DXVK's device the
same way.

Falling back, decided by `dxvk::Decide` (`src/common/DxvkConfig.hxx`):

- no DXVK, or it does not load or has no `Direct3DCreate9`;
- DXVK's `Direct3DCreate9` fails (no Vulkan loader or driver);
- DXVK lists no adapter (no Vulkan 1.3 GPU, or the chosen GPU is gone);
- the game's `CreateDevice` fails on DXVK's Direct3D: `fD3D::CreateDevice`
  releases it and tries once more on the system's;
- the game folder has its own `d3d9.dll` (another mod): Ember leaves that one
  in charge and loads nothing.

Each case draws with Direct3D 9 for that start, logs the reason and shows a
notice.

## What has been checked

On Windows 11 with RTX 3070 and RTX 3080 Ti, DXVK 3.1.1, through the earlier
lab switch (`SF4E_VULKAN=1` with the library beside Sidecar.dll), October
2026: the training self-test passes with the overlay drawing on DXVK's device;
a room match between two PCs, both on DXVK, passes the room self-test on both
sides; Alt+Enter to fullscreen and back keeps drawing; over seven minutes of
the attract loop the frame rate matches Direct3D 9 (60 fps). See
`ember-build\lab\roadmap\dxvk\TEST.md` for this branch's own runs.

## Not checked

- Wine and Proton. Proton already runs the game on DXVK, so the setting
  should change nothing there; with Proton's DXVK as the game's `d3d9.dll`,
  Ember sees no foreign library (it lives in the prefix's system folder) and
  would load its own on top. Leave Vulkan off under Proton.
- A two-PC match with this branch's Settings row, and the device-failure
  retry on a real failing driver.
