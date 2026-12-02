<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY III (Pixel Remaster) (`01002E2014158000`)

SQUARE ENIX CO., LTD. **Unity 2022.3.30f1**, rendering with **NVN**. `subsdk0` and `sdk` are byte-identical to [FINAL FANTASY](../01000EA014150000/README.md#builds)'s: `subsdk0=c781dd63daf0ddcdb9975da50a198f93`, `sdk=2aef2cffb104ee7c9e212fd2f4c731e9`. SDK 19.2.2, same as FINAL FANTASY's NPDM-read value — this profile's own header comment still says "SDK 14" (the generic survey guess) because no NPDM re-check has been done on this title specifically; the shared `sdk` module hash is the evidence it is the same SDK. Modules `main`, `subsdk0` and `sdk`.

## Status

**Registered in `nxGames`; plays on the Turnip driver (maintainer's manual session, 2026-12).** `game.tsv` and the shader tables are the generated ones from `scripts/build_ipa_from_nsp.py`, `dm/games/profile_guess.py` and `shader_split.py`, real on-device split output. The memory keys were carried over from FINAL FANTASY's hand-tuned values rather than taken from the generated survey (see [Memory](#memory)). The system driver has not been run: not blocking (same Unity/NVN pipeline FINAL FANTASY already runs, an undemanding 2D title), but stated plainly rather than implied.

The packed build is v196608, display version 1.2.0.

## Builds

| Module | Build ID |
|---|---|
| `main` | `a2fd98846a80b5918dab52822ad807ae` |
| `subsdk0` | `c781dd63daf0ddcdb9975da50a198f93` |
| `sdk` | `2aef2cffb104ee7c9e212fd2f4c731e9` |

Only `v196608` is registered. titledb lists a later `v262144` (2025-10-08); not registered here because no NSP of it has been dumped (see [FINAL FANTASY](../01000EA014150000/README.md) for the confirmed-identical pattern on that title).

## Shaders

- `shader_split.py` found 1,791 programs: 56 compute, 1 geometry, 869 pixel, 865 vertex (real on-device split).
- `shader_groups` is `/Data/=data`.
- No prewarm seed recorded yet.

## Memory

Carried over from FINAL FANTASY's proven values: `mem_reserve 0x440000000`, `mem_alias 0x400000000`, `mem_stack 0x28000000`, `app_pool 0xCD500000`, `sys_resource 0x1000000`. No crash has been seen with these on this title.

## Found on this game

- `romfs_marker` is `Data/StreamingAssets/aa/Switch/ff3_bgm_44_assets_all.bundle`, already made specific to this title (unlike [FINAL FANTASY II](../01006B7014156000/README.md#found-on-this-game), which still carries the generic cross-title default).

## Open

- System driver: not tested (non-blocking; see Status).
- The October `v262144` build is unregistered and unverified.
