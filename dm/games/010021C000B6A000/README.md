# The Binding of Isaac: Afterbirth+ (`010021C000B6A000`)

<!-- PEANUTS: Peanuts-only profile (Banana Native has none for this title) -->

Nicalis' *The Binding of Isaac: Afterbirth+* with the *Repentance* DLC (`010021C000B6B001`): Nicalis' KAGE engine on NVN through `nn::gfx`, SDK `13.3.5`, NEX `4.6.6` online libraries.

## Status

Plays (2026-11-30, AYN Thor, Turnip 27.0.0-R2): intro, title menu, character select, a new run, the first rooms with movement and attacks, sound. 59-60 fps in the menus, about 50-57 in rooms (GPU about 2 ms a frame; the long frames wait on the swapchain acquire). Packed on the PC from update 1.7.9b with the Repentance DLC: every module rewritten (main, subsdk0, subsdk1, sdk and the two NROs), 43 shaders from a device capture, all valid for `spirv-val`. Not on the release list.

## Builds

| Version | Content version | main build ID | Notes |
|---|---|---|---|
| 1.7.9b | `v524288` | `b6e5bdb9dc12e1d1a25cbfda17f4be24` | with the Repentance DLC |

## Files and shaders

- `main` is a small loader. The game is in two RomFS NROs, `.nro/AfterbirthPlus.nro` and `.nro/Repentance.nro` (`nn::ro`), which the pack rewrites as `nro0` / `nro1`. They import `movie::` from `subsdk1` (NintendoSDK_movie), so `modules` loads it.
- No game file holds a compiled shader: the game compiles every shader at run time with its own GLSLC (`subsdk0`), from GLSL strings in the NROs and `resources/shaders/*.vs` / `*.fs` in the RomFS. The PC split therefore gives `shaders: 0`.
- Shaders: 43 (23 pixel, 20 vertex), every one a GLSLC output captured on an AYN Thor with `DM_GLSLC_CAPTURE` (`dm/host/hle_glslc.c`) and read by `shader_split.py` from `glslc_capture/` (`/glslc_capture/=runtime` in `shader_groups`, as for Fire Emblem: Three Houses). All 43 are compiled during boot; a run to the menus added none. The PC builder refuses the game unless `DM_GLSLC_CAPTURE` names such a folder.

## Open

- **Build in the app** needs its first pass to pack an empty library for a profile whose every shader is a run-time output, and then go on to the capture boot (`docs/reference/shaders.md`, "Built-in shaders compiled with the game's own GLSLC"). With that, Build from the `.nup` on the AYN Thor captured the 43 shaders and ended ready in 2 min 15 s, with a library byte-identical to the PC-built one. Without it the first pass stops ("found no shaders in the game files"): use a PC pack with `DM_GLSLC_CAPTURE`. Build from the NSPs stops earlier on that phone's keys file (no `key_area_key_application_0c`).
- Memory keys are the survey guess; they held through the runs above.
- Not tested: saves across a relaunch, play past the first rooms, Qualcomm's system driver, a 10-minute session. A relaunch reads the warm cache (43 shaders, 0 stale). The frame rate is the game's own: the profile offers no cap.
- Frame pacing in rooms (about 50-57 fps, acquire waits of 10-11 ms in the long frames).
