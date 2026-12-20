# DXVK settings: where they live and how another program may edit them

Ember can draw the game through DXVK (Vulkan) instead of the system's
Direct3D 9: Settings, System, the Vulkan panel (the switch, the HUD, the
shader cache and the GPU rows) and the Vulkan options panel (frame pacing and picture). This page is the contract for
those settings, for Ember and for any other program that shows or changes them
(such as a launcher with its own DXVK panel). `DxvkSettingsDoc` in
`src/tests/dxvk_config_test.cxx` checks that the key table below matches the
code, so a change to one without the other fails the build's tests.

What DXVK is, in plain words: another way to draw the same game. It can run
smoother on some PCs, matches how the game runs on Linux and Steam Deck, and
has a performance overlay. It changes only the picture on this PC. The game's
simulation, its 60 frames a second, rollback and the match with the other
player are the same whichever way the game is drawn.

## Where they are stored

- File: `%APPDATA%\sf4e\settings.json` (the player's Ember settings).
- Format: JSON. The DXVK settings are one object at `netplay.dxvk`:

```json
{
  "schemaVersion": 1,
  "netplay": {
    "dxvk": { "version": 1, "enabled": true, "hud": "fps", "maxFrameLatency": 1 }
  }
}
```

- A key that is missing, of another type or outside its values loads as its
  default; the other keys load as saved. An object whose `version` is not `1`
  loads as all defaults (a later format will raise the number).
- Ember writes the whole object back, with every key, whenever the player saves
  any setting.

## What Ember writes from them, and when

Each start with `enabled` true, before the game creates Direct3D, Sidecar:

1. writes `%APPDATA%\sf4e\dxvk\dxvk.conf` from the keys below (only values that
   differ from DXVK's own defaults), then appends the player's own lines from
   `%APPDATA%\sf4e\dxvk.user.conf` (up to 64 KB). DXVK keeps the last value it
   reads for a key, so the player's own lines win. The generated file is
   rewritten at every such start; edit `dxvk.user.conf`, not it.
2. sets, unless the variable is already set: `DXVK_CONFIG_FILE` (the file
   above), `DXVK_LOG_PATH` (`%APPDATA%\sf4e\logs`, DXVK's log is
   `SSFIV_d3d9.log` there), `DXVK_HUD` (from `hud`), and `DXVK_SHADER_CACHE_PATH`
   (`%LOCALAPPDATA%\sf4e\dxvk\cache`) or `DXVK_SHADER_CACHE=0` (from
   `shaderCache`).
3. loads DXVK: `SF4E_DXVK_LIBRARY` when set (lab runs), else the pinned build
   Sidecar carries (`cmake/dxvk-pin.json`), written once to
   `%LOCALAPPDATA%\sf4e\dxvk\<release>-<hash>\dxvk_d3d9.dll`.

A `dxvk.conf` beside `SSFIV.exe` (from another mod) is not read while Ember's
Vulkan is on, because Ember names its own file with `DXVK_CONFIG_FILE`. Ember
logs that it found one, and the Extra dxvk.conf lines row says so; copy its
lines into `dxvk.user.conf` to keep them. If the game folder holds its own
`d3d9.dll` (another DXVK or a wrapper), the game loads that one; Ember then
leaves it in charge and does not load its own DXVK.

## Builds without DXVK

A build configured without `SF4E_DXVK_DLL` (for example Katie's Stable runner)
carries no DXVK. Its Settings > System shows neither the Vulkan nor the Vulkan
options panel (`CarriesDxvk` in `src/ui/VulkanRows.hxx`: no version, and no
DXVK drawing from a lab library), and `build-provenance.json` has `dxvk: null`
where a build with it has `dxvk: {tag, sha256}`. The field is informational:
packaging does not refuse a build either way.

## On, off and falling back

`enabled` turns Vulkan on for the next start. `SF4E_VULKAN=1` in the
environment also turns it on (lab runs). When it is on but DXVK cannot draw,
the game draws with the system's Direct3D 9 for that start, the log
(`%APPDATA%\sf4e\logs\sf4e.log`, lines starting `Display:`) says why, and the
menu shows a notice once:

| Reason | When |
|---|---|
| library missing | no DXVK, or it would not load |
| no Vulkan | DXVK's `Direct3DCreate9` failed (no Vulkan driver) |
| no GPU | DXVK found no GPU it can use (or none matching `deviceFilter`) |
| device failed | DXVK could not create the device; the game's second try uses Direct3D 9 |
| foreign d3d9.dll | the game folder has its own `d3d9.dll` |

## Keys

Default is the value as JSON. DXVK names the `dxvk.conf` key or environment
variable it becomes.

| Key | Type | Values | Default | DXVK |
|---|---|---|---|---|
| `version` | integer | 1 | `1` | - |
| `enabled` | boolean | `true`, `false` | `false` | - |
| `hud` | string | `off`, `fps`, `full` | `"off"` | `DXVK_HUD` |
| `shaderCache` | boolean | `true`, `false` | `true` | `DXVK_SHADER_CACHE`, `DXVK_SHADER_CACHE_PATH` |
| `deviceFilter` | string | part of a GPU name, up to 255 bytes, no `"` or control characters | `""` | `dxvk.deviceFilter` (only while a GPU of that name is present) |
| `hideIntegratedGraphics` | boolean | `true`, `false` | `false` | `dxvk.hideIntegratedGraphics` |
| `enableDescriptorBuffer` | string | `auto`, `true`, `false` | `"auto"` | `dxvk.enableDescriptorBuffer` |
| `enableDescriptorHeap` | string | `auto`, `true`, `false` | `"auto"` | `dxvk.enableDescriptorHeap` (`auto` is written as `False`) |
| `enableGraphicsPipelineLibrary` | string | `auto`, `true`, `false` | `"auto"` | `dxvk.enableGraphicsPipelineLibrary` |
| `allowFse` | boolean | `true`, `false` | `false` | `dxvk.allowFse` |
| `presentInterval` | integer | -1, 0 | `-1` | `d3d9.presentInterval` |
| `maxFrameRate` | integer | 0, or 120 to 1000 | `0` | `d3d9.maxFrameRate` |
| `maxFrameLatency` | integer | 0 to 16 | `0` | `d3d9.maxFrameLatency` |
| `tearFree` | string | `auto`, `true`, `false` | `"auto"` | `dxvk.tearFree` |
| `latencySleep` | string | `auto`, `true`, `false` | `"auto"` | `dxvk.latencySleep` |
| `latencyTolerance` | integer | 0 to 20000 (microseconds) | `1000` | `dxvk.latencyTolerance` |
| `forceRefreshRate` | integer | 0, or 60 to 1000 | `0` | `d3d9.forceRefreshRate` |
| `floatEmulation` | string | `auto`, `true`, `false`, `strict` | `"auto"` | `d3d9.floatEmulation` |
| `samplerAnisotropy` | integer | -1 to 16 | `-1` | `d3d9.samplerAnisotropy` |

Every DXVK key above was checked against the `dxvk.conf` and the option
parsing (`getOption`) of DXVK v3.1.1 (commit `b1a1c99ab52b`), the pinned
release. DXVK v3.2.1, the newest release, removed `dxvk.latencySleep` and
`dxvk.latencyTolerance`, so the pin stays on v3.1.1.

### Values Ember does not keep, and why

The game simulates at 60 frames a second under its own frame limiter, and
Ember's pacing moves single frames by a few milliseconds to keep two players
in step. A value that would hold frames against that is replaced:

- `presentInterval` 1 and up (VSync on) becomes -1. VSync makes each frame wait
  for the screen, which adds input lag and swallows the pacing shifts. Ember
  already keeps the game's own VSync off for the same reason. For a picture
  without tearing use `tearFree` `true` instead (mailbox present, no wait).
- `maxFrameRate` 1 to 119, and negative values, become 0 (no cap). A cap near
  60 would hold frames the pacing moves; a cap of 120 or more never engages at
  the game's 60 frames.
- `forceRefreshRate` under 60 becomes 0. It only picks the fullscreen display
  mode; the game still runs at 60.
- `maxFrameLatency` outside 0 to 16, `latencyTolerance` outside 0 to 20000 and
  `samplerAnisotropy` outside -1 to 16 become their defaults.

`enableDescriptorHeap` `auto` is written as `dxvk.enableDescriptorHeap =
False`, a safety setting from DXVK 3.2 and 3.2.1 that v3.1.1 lacks. In
v3.1.1, Auto turns descriptor heaps on for NVIDIA's driver 595.84 and later
and for AMD's Windows driver. DXVK 3.2 turned them off on AMD's Windows driver
(DXVK #5837), and 3.2.1 turned them off on NVIDIA Blackwell (RTX 50), where a
driver issue hangs the GPU (#6067); 3.2.1 tells Blackwell by the Vulkan
property `meshAndTaskShaderDerivatives` on NVIDIA's driver. Ember writes the
file before DXVK opens a Vulkan device, so it cannot read that property, and
writes False on every GPU instead: the other Windows drivers already have
heaps off, descriptor buffers stay available, and the CPU time heaps save is
tiny for SF4. `true` writes True, for a player who wants heaps anyway.

`latencySleep` has no effect in DXVK v3.1.1 while a game paces itself with its
own limiter, as SF4 always does; it is kept for players who use it and the row
says so. Faster display (the game's render thread off) is independent of all
of these.

The old `dxvk.conf` some players use with another DXVK patch maps onto these
keys one to one; its `d3d9.presentInterval = 1` and `d3d9.maxFrameRate` values
under 120 are the ones Ember replaces.

## Editing from another program

- Read and write `netplay.dxvk` only; leave every other key of the file as it is.
- Take the settings lock while you do: open `%APPDATA%\sf4e\settings.lock` for
  read and write with no sharing (Windows `CreateFileW` with share mode 0,
  `OPEN_ALWAYS`) and keep it open until your write is done. Ember holds it for
  a few milliseconds at a time and waits up to half a second for it.
- Write a new file and rename it over `settings.json`, so a crash never leaves
  half a file.
- Changes apply the next time the game starts. While the game is closed, any
  edit is safe. While it runs, Ember saves the whole object again whenever the
  player changes any setting in the menu, from what it read at start plus the
  player's changes, so an outside edit made during play is kept only if the
  player changes no setting before quitting. Edit while the game is closed.
- Write `version` 1. Values outside the table are replaced as described above
  when Ember loads them.
