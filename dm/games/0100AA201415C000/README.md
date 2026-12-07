<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY V (Pixel Remaster) (`0100AA201415C000`)

SQUARE ENIX CO., LTD. **Unity 2022.3.30f1**, rendering with **NVN**. `subsdk0` and `sdk` are byte-identical to [FINAL FANTASY](../01000EA014150000/README.md#builds)'s: `subsdk0=c781dd63daf0ddcdb9975da50a198f93`, `sdk=2aef2cffb104ee7c9e212fd2f4c731e9`. SDK 19.2.2, same as FINAL FANTASY's NPDM-read value — this profile's own header comment still says "SDK 14" (the generic survey guess) because no NPDM re-check has been done on this title specifically; the shared `sdk` module hash is the evidence it is the same SDK. Modules `main`, `subsdk0` and `sdk`.

## Status

**Registered in `nxGames`; plays on the Turnip driver (maintainer's manual session, 2026-12).** `game.tsv` and the shader tables are the generated ones from `scripts/build_ipa_from_nsp.py`, `dm/games/profile_guess.py` and `shader_split.py`, real on-device split output. The memory keys were carried over from FINAL FANTASY's hand-tuned values rather than taken from the generated survey (see [Memory](#memory)). The system driver has not been run: not blocking (same Unity/NVN pipeline FINAL FANTASY already runs, an undemanding 2D title), but stated plainly rather than implied.

The packed build is v327680, display version 1.2.0. This is the biggest shader set of the six by a wide margin (see [Shaders](#shaders)).

## Builds

| Module | Build ID |
|---|---|
| `main` | `398e519cea82a9bd850888b1b04fccbc` |
| `subsdk0` | `c781dd63daf0ddcdb9975da50a198f93` |
| `sdk` | `2aef2cffb104ee7c9e212fd2f4c731e9` |

Only `v327680` is registered. titledb lists a later `v393216` (2025-10-08); not registered here because no NSP of it has been dumped (see [FINAL FANTASY](../01000EA014150000/README.md) for the confirmed-identical pattern on that title).

## Shaders

- `shader_split.py` found 4,203 programs: 56 compute, 1 geometry, 2,075 pixel, 2,071 vertex (real on-device split) — more than double any other title in this series (FFVI, the next largest, has 3,753).
- `shader_groups` is `/Data/=data`.
- No prewarm seed recorded yet: given the shader count, a first start's frame-path pipeline compiles are likely more noticeable here than on FFI-IV.

## Memory

Carried over from FINAL FANTASY's proven values: `mem_reserve 0x440000000`, `mem_alias 0x400000000`, `mem_stack 0x28000000`, `app_pool 0xCD500000`, `sys_resource 0x1000000`. No crash has been seen with these on this title, despite it having far more shaders than the profile these values were tuned on.

## Found on this game

- `romfs_marker` is `Data/StreamingAssets/aa/Switch/ff5_bgm_55_assets_all.bundle`, already made specific to this title.

## Open

- System driver: not tested (non-blocking; see Status).
- The October `v393216` build is unregistered and unverified.
- The large shader count here is otherwise unremarked on; worth a first-launch pipeline-compile check once the automated pass runs.
