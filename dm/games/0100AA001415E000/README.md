<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY VI (Pixel Remaster) (`0100AA001415E000`)

SQUARE ENIX CO., LTD. **Unity 2022.3.30f1**, rendering with **NVN**. `subsdk0` and `sdk` are byte-identical to [FINAL FANTASY](../01000EA014150000/README.md#builds)'s: `subsdk0=c781dd63daf0ddcdb9975da50a198f93`, `sdk=2aef2cffb104ee7c9e212fd2f4c731e9`. SDK 19.2.2, same as FINAL FANTASY's NPDM-read value — this profile's own header comment still says "SDK 14" (the generic survey guess) because no NPDM re-check has been done on this title specifically; the shared `sdk` module hash is the evidence it is the same SDK. Modules `main`, `subsdk0` and `sdk`.

## Status

**Registered in `nxGames`; plays on the Turnip driver (maintainer's manual session, 2026-12, including a multi-minute dungeon run seen mid-play at 60 fps).** `game.tsv` and the shader tables are the generated ones from `scripts/build_ipa_from_nsp.py`, `dm/games/profile_guess.py` and `shader_split.py`, real on-device split output. The memory keys were carried over from FINAL FANTASY's hand-tuned values rather than taken from the generated survey (see [Memory](#memory)). The system driver has not been run: not blocking (same Unity/NVN pipeline FINAL FANTASY already runs, an undemanding 2D title), but stated plainly rather than implied.

The packed build is v393216, display version **1.2.1** — the only title in this series whose display version differs from the others (FFII-V report 1.2.0).

## Builds

| Module | Build ID |
|---|---|
| `main` | `e77331aa7883b5886f853491d38d61ef` |
| `subsdk0` | `c781dd63daf0ddcdb9975da50a198f93` |
| `sdk` | `2aef2cffb104ee7c9e212fd2f4c731e9` |

Only `v393216` is registered. titledb lists a later `v458752` (2025-10-08); not registered here because no NSP of it has been dumped (see [FINAL FANTASY](../01000EA014150000/README.md) for the confirmed-identical pattern on that title).

## Shaders

- `shader_split.py` found 3,753 programs: 56 compute, 1 geometry, 1,850 pixel, 1,846 vertex (real on-device split) — second largest of the six, well above FFI-IV but below FFV's 4,203.
- `shader_groups` is `/Data/=data`.
- No prewarm seed recorded yet.

## Memory

Carried over from FINAL FANTASY's proven values: `mem_reserve 0x440000000`, `mem_alias 0x400000000`, `mem_stack 0x28000000`, `app_pool 0xCD500000`, `sys_resource 0x1000000`. No crash has been seen with these on this title; a manual session reached a multi-minute dungeon area with a performance overlay reporting 60 fps and no issues.

## Found on this game

- `romfs_marker` is `Data/StreamingAssets/aa/Switch/ff6_bgm_60_assets_all.bundle`, already made specific to this title.

## Open

- System driver: not tested (non-blocking; see Status).
- The October `v458752` build is unregistered and unverified.
