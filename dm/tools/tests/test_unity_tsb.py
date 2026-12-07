"""patch_nso.py's rule for Unity 2018's ThreadedStreamBuffer handshake (unity_tsb_sites, unity_2018_version, ldar_word): hand-assembled words in the shapes of
Pokémon Mystery Dungeon DX's and FINAL FANTASY CRYSTAL CHRONICLES Remastered Edition's patches.tsv rows (original word 080140b9, ldr w8,[x8], after
add x8, x19, #0x118), and, when a game's main is given, the rule's sites against the rows that list them."""
import ast
import os
from pathlib import Path
import re
import struct
import sys
from typing import Any
import unittest

TOOLS = Path(__file__).resolve().parents[1]
tree = ast.parse((TOOLS / 'patch_nso.py').read_text(encoding='utf-8'))   # the program loads and rewrites an image: compile only the rule
NAMES = {'unity_tsb_sites', 'unity_2018_version', 'ldar_word'}
CONSTS = {'UNITY_VERSION', 'UNITY_TSB_PAIRS', 'STLR_W_B', 'BRANCH_B3'}
ns: dict[str, Any] = {'struct': struct, 're': re}
exec(compile(ast.Module([n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in NAMES
                         or isinstance(n, ast.Assign) and any(getattr(t, 'id', None) in CONSTS for t in n.targets)], []), 'patch_nso.py', 'exec'), ns)
sites, version, ldar_word = ns['unity_tsb_sites'], ns['unity_2018_version'], ns['ldar_word']

NOP = 0xD503201F
def add(d, n, imm): return 0x91000000 | imm << 10 | n << 5 | d   # add xd, xn, #imm
def stlr(t, n, x=0): return 0x889FFC00 | x << 30 | n << 5 | t      # stlr wt / xt, [xn]
def ldr(t, n, off=0): return 0xB9400000 | off // 4 << 10 | n << 5 | t   # ldr wt, [xn, #off]
def ldar(t, n): return 0x88DFFC00 | n << 5 | t
def cbz(t, words): return 0x34000000 | (words & 0x7FFFF) << 5 | t
def tbnz0(t, words): return 0x37000000 | (words & 0x3FFF) << 5 | t    # tbnz wt, #0
def b(words): return 0x14000000 | (words & 0x3FFFFFF)
def bl(words): return 0x94000000 | (words & 0x3FFFFFF)
def img(*w): return b''.join(struct.pack('<I', x) for x in w)
def find(code, ordered=None): return sites(code, [(0, len(code))], ordered)

# The writer as both games' rows describe it (and Monster Sanctuary 2.1.0's main has it): the write position = start + count, stored with a store-release, then a plain
# load of "reader sleeping"; x19 the buffer, x8 / x9 the addresses
LDR_114, LDR_108, ADD_W8 = ldr(8, 19, 0x114), ldr(9, 19, 0x108), 0x0B080128   # ldr w8,[x19,#0x114]; ldr w9,[x19,#0x108]; add w8, w9, w8
def handshake(f1, f2, between=(), tail=(cbz(8, 4),)):
    """[pad, the writer's two loads], add x9, x19, #f1; stlr w8, [x9]; between...; add x8, x19, #f2; ldr w8, [x8]; tail: the words and the ldr's offset"""
    head = (NOP, LDR_114, LDR_108, ADD_W8, add(9, 19, f1), stlr(8, 9), *between, add(8, 19, f2))
    return img(*head, ldr(8, 8), *tail, NOP, NOP, NOP, NOP), 4 * len(head)


class Sites(unittest.TestCase):
    def test_rows_words(self):   # the rows' original and new words: 080140b9 ldr w8,[x8] → 08fddf88 ldar w8,[x8]; 290140b9 ldr w9,[x9] → 29fddf88
        for old, new in (('080140b9', '08fddf88'), ('290140b9', '29fddf88')):
            w = struct.unpack('<I', bytes.fromhex(old))[0]
            self.assertEqual(struct.pack('<I', ldar_word(w)).hex(), new)
        self.assertEqual(struct.pack('<I', ldr(8, 8)).hex(), '080140b9')

    def test_each_pair_found(self):
        for f1, f2 in ((0x80, 0x118), (0x118, 0x80), (0x40, 0xD8), (0xD8, 0x40)):
            code, at = handshake(f1, f2)
            self.assertEqual(find(code), [at], f'{f1:#x} → {f2:#x}')

    def test_reader_going_to_sleep(self):   # PMD main+0x1684438 / main+0x1684440: add x8, x19, #0x118; stlr w9, [x8]; add x8, x19, #0x80; ldr w8, [x8]
        code = img(NOP, add(8, 19, 0x118), stlr(9, 8), add(8, 19, 0x80), ldr(8, 8), NOP)
        self.assertEqual(find(code), [16])
        code = img(NOP, add(9, 20, 0xD8), stlr(10, 9), add(9, 20, 0x40), ldr(9, 9), NOP)   # the writer's mirror: 290140b9, ldr w9,[x9]
        self.assertEqual(find(code), [16])

    def test_add_two_words_back(self):   # add x8, x19, #0x80; add w9, w10, w9; stlr w9, [x8] (Monster Sanctuary's readers)
        code = img(add(8, 19, 0x40), 0x0B090149, stlr(9, 8), add(8, 19, 0xD8), ldr(8, 8), NOP)
        self.assertEqual(find(code), [16])

    def test_conditional_branch_falls_through(self):   # a tbnz or a b.eq that skips the check: the path that falls through stored first
        code, at = handshake(0x80, 0x118, between=(tbnz0(1, 3),))
        self.assertEqual(find(code), [at])

    def test_already_ordered(self):   # Monster Sanctuary's Unity 2018.4.23: both "going to sleep" loads are ldar already
        code = img(NOP, add(8, 19, 0x118), stlr(25, 8), add(8, 19, 0x80), ldar(8, 8), NOP)
        got = []
        self.assertEqual(find(code, got), [])
        self.assertEqual(got, [16])

    def test_not_the_handshake(self):
        cases = {
            'not a pair (0x80 then 0x40)': handshake(0x80, 0x40)[0],
            'not a pair (0x118 then 0x118)': handshake(0x118, 0x118)[0],
            'another base': img(NOP, add(9, 19, 0x80), stlr(8, 9), add(8, 20, 0x118), ldr(8, 8), NOP),
            'an ldr with an offset': img(NOP, add(9, 19, 0x80), stlr(8, 9), add(8, 19, 0x118), ldr(8, 8, 4), NOP),
            'the partner loaded from the base with an offset': img(NOP, add(9, 19, 0x80), stlr(8, 9), ldr(8, 19, 0x118), NOP, NOP),
            'stlr x': img(NOP, add(9, 19, 0x40), stlr(8, 9, 1), add(8, 19, 0xD8), ldr(8, 8), NOP),
            'an ldr x': img(NOP, add(9, 19, 0x80), stlr(8, 9), add(8, 19, 0x118), ldr(8, 8) | 1 << 30, NOP),
            'no add before the stlr': img(NOP, NOP, stlr(8, 9), add(8, 19, 0x118), ldr(8, 8), NOP),
            'the add four words back': img(add(9, 19, 0x80), NOP, NOP, NOP, stlr(8, 9), add(8, 19, 0x118), ldr(8, 8), NOP),
            'the stlr address written after the add': img(NOP, add(9, 19, 0x80), 0xAA1403E9, stlr(8, 9), add(8, 19, 0x118), ldr(8, 8), NOP),   # mov x9, x20
            'the base written': handshake(0x80, 0x118, between=(0xAA1503F3,))[0],   # mov x19, x21
            'the load address used before': img(NOP, add(9, 19, 0x80), stlr(8, 9), add(8, 19, 0x118), 0xF9400100, ldr(8, 8), NOP),   # ldr x0, [x8]
            'a b between': handshake(0x80, 0x118, between=(b(2), NOP))[0],
            'a call between': handshake(0x80, 0x118, between=(bl(0x100),))[0],
            'a ret between': handshake(0x80, 0x118, between=(0xD65F03C0,))[0],
            'too far': handshake(0x80, 0x118, between=(NOP,) * 16)[0],
        }
        for name, code in cases.items():
            got = []
            self.assertEqual(find(code, got), [], name)
            self.assertEqual(got, [], name)

    def test_a_branch_target_between(self):   # another path joins between the store and the load: it did not store
        code, at = handshake(0x80, 0x118)
        join = at - 4   # the add x8, x19, #0x118
        for branch in (b((join - (len(code) - 4)) // 4), cbz(3, (join - (len(code) - 4)) // 4), tbnz0(3, (join - (len(code) - 4)) // 4)):
            joined = code[:-4] + img(branch)   # the last pad word jumps back to the add
            self.assertEqual(find(joined), [], f'{branch:08x}')
        to_ldr = code[:-4] + img(b((at - (len(code) - 4)) // 4))   # a jump straight to the load
        self.assertEqual(find(to_ldr), [])
        to_stlr = code[:-4] + img(b((at - 12 - (len(code) - 4)) // 4))   # a jump to the stlr itself: that path stores
        self.assertEqual(find(to_stlr), [at])

    def test_many_and_range(self):
        one, at = handshake(0x80, 0x118)
        code = one + one + img(NOP, add(8, 19, 0x118), stlr(9, 8), add(8, 19, 0x80), ldr(8, 8), NOP)
        self.assertEqual(find(code), [at, len(one) + at, 2 * len(one) + 16])
        self.assertEqual(sites(code, [(len(one), 2 * len(one))]), [len(one) + at])
        self.assertEqual(sites(code, [(0, at)]), [])   # the load outside the range


class Fingerprint(unittest.TestCase):
    def test_unity_2018(self):
        self.assertEqual(version(b'\0' * 64 + b'UnityGfxDeviceWorker\0' + b'2018.4.23f1\0'), '2018.4.23f1')
        self.assertEqual(version(b'2018.3.12f1\0..UnityGfxDeviceWorker'), '2018.3.12f1')

    def test_not_unity_2018(self):
        self.assertIsNone(version(b'UnityGfxDeviceWorker\0' + b'2017.4.10f1\0'))   # Hollow Knight
        self.assertIsNone(version(b'UnityGfxDeviceWorker\0' + b'2021.3.26f1\0'))   # My Time at Sandrock
        self.assertIsNone(version(b'2018.4.2f1\0'))   # no Unity thread
        self.assertIsNone(version(b'UnityGfxDeviceWorker\0'))


def game_main(var):
    """(image, its code ranges as the rewriter takes them, build ID) of the main NSO an environment variable names, or None"""
    p = os.environ.get(var)
    if not p or not Path(p).is_file(): return None
    sys.path.insert(0, str(TOOLS))
    import nso, nso_code
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    m = nso.cli_read(p); image = bytes(m.image); md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True
    blocks = nso_code.data_blocks(image, m.text_end, md, lambda pieces: [nso_code.count_undecodable(image, s, e, md) for s, e in pieces])
    return image, list(zip([0] + [e for _, e in blocks], [s for s, _ in blocks] + [m.text_end])), m.build_id[:0x10].hex()


class ListedSites(unittest.TestCase):
    """The rule against the rows that list its sites today: it must find exactly them (a contributor with the game closes this; until then the rows stay).
    NX_TEST_PMD_MAIN: Pokémon Mystery Dungeon DX 1.0.0's main (131 rows); NX_TEST_FFCC_MAIN: FINAL FANTASY CRYSTAL CHRONICLES Remastered Edition 1.0.3's main (8 rows)"""
    def check(self, var, gid, count):
        got = game_main(var)
        if got is None: self.skipTest(f'{var}: no main NSO of {gid}')
        image, ranges, bid = got
        sys.path.insert(0, str(TOOLS))
        import nso_match
        rows = nso_match.read_patch_table(str(TOOLS.parent / 'games' / gid / 'patches.tsv'))['CUTS'].get(bid)
        self.assertIsNotNone(rows, f'{var}: build {bid} has no rows in {gid}/patches.tsv')
        self.assertEqual(len(rows), count)
        self.assertIsNotNone(version(image), 'no Unity 2018 fingerprint')
        found = sites(image, ranges)
        self.assertEqual(found, sorted(o for o, _, _, _ in rows))
        for o, old, new, _ in rows:
            w = struct.unpack_from('<I', image, o)[0]
            self.assertEqual((struct.pack('<I', w).hex(), struct.pack('<I', ldar_word(w)).hex()), (old, new), f'{o:#x}')

    def test_pokemon_mystery_dungeon_dx(self): self.check('NX_TEST_PMD_MAIN', '01003D200BAA2000', 131)

    def test_final_fantasy_crystal_chronicles(self): self.check('NX_TEST_FFCC_MAIN', '0100CE4010AAC000', 8)

    def test_monster_sanctuary(self):   # 2.1.0 (Unity 2018.4.23f1), no rows: 131 plain loads in three clusters, the two "going to sleep" loads ldar already
        got = game_main('NX_TEST_MS_MAIN')
        if got is None: self.skipTest('NX_TEST_MS_MAIN: no main NSO of 0100A0F00DA68000')
        image, ranges, _ = got
        self.assertEqual(version(image), '2018.4.23f1')
        ordered = []
        found = sites(image, ranges, ordered)
        self.assertEqual((len(found), len(ordered)), (131, 2))
        self.assertEqual({struct.unpack_from('<I', image, o)[0] for o in found}, {ldr(8, 8)})


if __name__ == '__main__':
    unittest.main()
