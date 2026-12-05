<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY II (Pixel Remaster) (`01006B7014156000`)

SQUARE ENIX CO., LTD. **Unity 2022.3.30f1**, rendering with **NVN**. `subsdk0` and `sdk` are byte-identical to [FINAL FANTASY](../01000EA014150000/README.md#builds)'s: `subsdk0=c781dd63daf0ddcdb9975da50a198f93`, `sdk=2aef2cffb104ee7c9e212fd2f4c731e9`. SDK 19.2.2, same as FINAL FANTASY's NPDM-read value — this profile's own header comment still says "SDK 14" (the generic survey guess) because no NPDM re-check has been done on this title specifically; the shared `sdk` module hash is the evidence it is the same SDK. Modules `main`, `subsdk0` and `sdk`.

## Status

**Registered in `nxGames`; plays on the Turnip driver (maintainer's manual session, 2026-12).** `game.tsv` and the shader tables are the generated ones from `scripts/build_ipa_from_nsp.py`, `dm/games/profile_guess.py` and `shader_split.py`, real on-device split output (not the fake/stub engine). The memory keys were carried over from FINAL FANTASY's hand-tuned values rather than taken from the generated survey, since both games hit the same Unity allocator pattern (see [Memory](#memory)). The system driver has not been run: not blocking (same Unity/NVN pipeline FINAL FANTASY already runs, an undemanding 2D title), but stated plainly rather than implied.

The packed build is v196608, display version 1.2.0.

## Builds

| Module | Build ID |
|---|---|
| `main` | `c3e3f12d5c46367da151be3710fe2b84` |
| `subsdk0` | `c781dd63daf0ddcdb9975da50a198f93` |
| `sdk` | `2aef2cffb104ee7c9e212fd2f4c731e9` |

Only `v196608` is registered. titledb lists a later `v262144` (2025-10-08); it is not registered here because no NSP of it has been dumped, so there are no build IDs to confirm it changed nothing (see [FINAL FANTASY](../01000EA014150000/README.md), whose two registered builds are confirmed byte-identical across the same March/October gap — the same is likely but unverified here).

## Shaders

- `shader_split.py` found 1,733 programs: 56 compute, 1 geometry, 840 pixel, 836 vertex (real on-device split, from `shader_map.tsv`/`shader_facts.tsv`/`shader_pairs.tsv` row counts).
- `shader_groups` is `/Data/=data`, same grouping pattern as the rest of the series.
- No prewarm seed recorded yet: a first start makes its pipelines on the frame path.

## Memory

Carried over from FINAL FANTASY's proven values rather than the generated survey's raw guess (`game.tsv`'s own comment): `mem_reserve 0x440000000`, `mem_alias 0x400000000`, `mem_stack 0x28000000`, `app_pool 0xCD500000`, `sys_resource 0x1000000`. No crash has been seen with these on this title; they have not been independently stress-tested the way FINAL FANTASY's were (see that profile's [Memory](../01000EA014150000/README.md#memory) section for the crash history these values come from).

## Found on this game

- `romfs_marker` is still `Data/StreamingAssets/aa/Switch/ff6_battle_effect_assets_all.bundle`, the generic cross-title file the generator seeds every Pixel Remaster profile with, rather than a file unique to this game's dump. It works (`check-profiles.sh` passes), but should be swapped for an FFII-specific marker the way FINAL FANTASY's was.

## Open

- System driver: not tested (non-blocking; see Status).
- `romfs_marker` not yet made FFII-specific (see above).
- The October `v262144` build is unregistered and unverified (see [Builds](#builds)).
