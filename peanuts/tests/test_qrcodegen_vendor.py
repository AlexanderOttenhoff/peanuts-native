"""Project Nayuki's MIT QR code library for Java (dm/third_party/qrcodegen): the four files the launcher's pairing code needs, never edited here, shipped like
the other code in dm/third_party. QRCODEGEN.sha256 names the upstream commit and every file's SHA-256 (peanuts/scripts/qrcodegen-vendor.sh writes it, with
the README and the commit in dm/third_party/README.md's row); a file changed, added or taken away fails here. With QRCODEGEN set to a QR-Code-generator
checkout, every Java file is also compared with that commit upstream."""
import hashlib
import os
import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
LIB = REPO / 'dm/third_party/qrcodegen'
PKG = 'java/io/nayuki/qrcodegen/'
UPSTREAM = 'java/src/main/java/io/nayuki/qrcodegen/'


class Vendored(unittest.TestCase):
    def commit(self):
        m = re.match(r'^# qrcodegen ([0-9a-f]{40}) ', (LIB / 'QRCODEGEN.sha256').read_text(encoding='utf-8').splitlines()[0])
        self.assertIsNotNone(m, 'the first line names the upstream commit')
        return m.group(1)

    def listed(self):
        out = {}
        for line in (LIB / 'QRCODEGEN.sha256').read_text(encoding='utf-8').splitlines()[1:]:
            m = re.fullmatch(r'([0-9a-f]{64})  (\S+)', line)
            self.assertIsNotNone(m, line)
            out[m.group(2)] = m.group(1)
        return out

    def test_the_copy_is_unchanged(self):
        listed = self.listed()
        here = {p.relative_to(LIB).as_posix() for p in LIB.rglob('*') if p.is_file() and p.name not in ('QRCODEGEN.sha256', 'README.md')}
        self.assertEqual(here, set(listed), 'files added to or taken from the copy: run peanuts/scripts/qrcodegen-vendor.sh')
        for path, digest in listed.items():
            self.assertEqual(hashlib.sha256((LIB / path).read_bytes()).hexdigest(), digest, f'{path} differs from upstream: copy it again with the script')

    def test_the_same_as_upstream(self):
        up = os.environ.get('QRCODEGEN')
        if not up:
            self.skipTest('QRCODEGEN is not set to a QR-Code-generator checkout')
        commit = self.commit()
        for path, digest in self.listed().items():
            if path == 'LICENSE':
                continue   # upstream's notice is a section of its Readme
            data = subprocess.run(['git', '-C', up, 'show', f'{commit}:{UPSTREAM}{path[len(PKG):]}'], capture_output=True, check=True).stdout
            self.assertEqual(hashlib.sha256(data).hexdigest(), digest, f'{path} is not upstream {commit[:7]}')

    def test_the_mit_notice_travels_with_it(self):
        lic = (LIB / 'LICENSE').read_text(encoding='utf-8')
        self.assertIn('Project Nayuki. (MIT License)', lic)
        self.assertIn('Permission is hereby granted, free of charge', lic)
        self.assertIn('dm/third_party/qrcodegen/', (REPO / 'android/NOTICE.md').read_text(encoding='utf-8'), 'android/NOTICE.md names the copy and its license')

    def test_only_the_library(self):
        self.assertEqual(sorted(p.name for p in LIB.iterdir()), ['LICENSE', 'QRCODEGEN.sha256', 'README.md', 'java'])
        for p in (LIB / 'java').rglob('*'):
            if p.is_file():
                self.assertEqual(p.suffix, '.java', p)
                self.assertTrue(p.relative_to(LIB).as_posix().startswith(PKG), p)
                self.assertRegex(p.read_text(encoding='utf-8'), r'(?m)^package io\.nayuki\.qrcodegen;', p.name)

    def test_the_readme_and_the_table_say_what_is_here(self):
        commit = self.commit()
        readme = (LIB / 'README.md').read_text(encoding='utf-8')
        self.assertIn(commit, readme)
        self.assertIn('**unmodified**', readme)
        row = [line for line in (REPO / 'dm/third_party/README.md').read_text(encoding='utf-8').splitlines() if line.startswith('| `qrcodegen/` |')]
        self.assertEqual(len(row), 1, 'one row for qrcodegen/ in dm/third_party/README.md')
        self.assertIn(f'qrcodegen commit `{commit[:7]}`', row[0])
        self.assertIn('`qrcodegen/LICENSE` (MIT)', row[0])

    def test_the_app_compiles_it(self):
        line = [s for s in (REPO / 'android/app/build.gradle').read_text(encoding='utf-8').splitlines() if "'../../dm/third_party/qrcodegen/java'" in s]
        self.assertEqual(len(line), 1)
        self.assertIn('java.srcDirs +=', line[0])

    def test_the_overlay_owns_it(self):
        self.assertIn('dm/third_party/qrcodegen/', (REPO / 'PEANUTS.md').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
