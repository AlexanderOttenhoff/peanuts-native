#!/bin/sh
# qrcodegen-vendor.sh <QR-Code-generator checkout> [<commit>] : copies Project Nayuki's QR Code generator library for Java (MIT,
# https://github.com/nayuki/QR-Code-generator, java/src/main/java/io/nayuki/qrcodegen) into dm/third_party/qrcodegen/, word for word: the four files
# the launcher's pairing code needs (QrCode, QrSegment, BitBuffer, DataTooLongException; QrSegmentAdvanced, kanji and the demo are left out). Upstream has no
# LICENSE file: its MIT notice is the Readme's "License" section (and each file's header), which becomes LICENSE here. Writes QRCODEGEN.sha256 (the commit,
# then a SHA-256 and a path a line), README.md, and the commit in dm/third_party/README.md's row. peanuts/tests/test_qrcodegen_vendor.py checks the copy
# against that list, so a change to the copy fails the tests. <commit> defaults to the checkout's HEAD.
set -eu
src="${1:?usage: qrcodegen-vendor.sh <QR-Code-generator checkout> [<commit>]}"
rev="${2:-HEAD}"
cd "$(git rev-parse --show-toplevel)"
dst="dm/third_party/qrcodegen"
pkg="java/io/nayuki/qrcodegen"
lib="java/src/main/java/io/nayuki/qrcodegen"
files="BitBuffer DataTooLongException QrCode QrSegment"
commit=$(git -C "$src" rev-parse --verify "$rev^{commit}")
short=$(git -C "$src" rev-parse --short=7 "$commit")
rm -rf "$dst"
mkdir -p "$dst/$pkg"
for f in $files; do git -C "$src" show "$commit:$lib/$f.java" > "$dst/$pkg/$f.java"; done
git -C "$src" show "$commit:Readme.markdown" | sed -n '/^License$/,$p' | sed '1,3d' > "$dst/LICENSE"
grep -q 'Permission is hereby granted, free of charge' "$dst/LICENSE" || { echo "qrcodegen-vendor: $commit's Readme has no MIT License section"; exit 1; }
{
    echo "# qrcodegen $commit $lib (the files the launcher needs) and the Readme's License section as LICENSE, unchanged (peanuts/scripts/qrcodegen-vendor.sh)"
    (cd "$dst" && sha256sum LICENSE $(for f in $files; do echo "$pkg/$f.java"; done))
} > "$dst/QRCODEGEN.sha256"
lines=$(cat $(for f in $files; do echo "$dst/$pkg/$f.java"; done) | wc -l | tr -d ' ')
cat > "$dst/README.md" <<EOF
# qrcodegen: the QR code encoder for the phone viewer's pairing code

<!-- PEANUTS: this folder is Peanuts Native's; upstream Banana Native has none of it. Written by peanuts/scripts/qrcodegen-vendor.sh: do not edit by hand. -->

Settings › Screens › Companion on another device shows a QR code (\`pncompanion://<address>:<port>/v1?k=<code>\`) that a phone viewer scans once
(dev.peanuts.PhoneLink). The code is drawn with the Java library of [Project Nayuki's QR Code generator](https://github.com/nayuki/QR-Code-generator),
package \`io.nayuki.qrcodegen\`. Upstream: \`$lib/\` at commit \`$commit\` (\`$short\`), **unmodified**. License: MIT, see
[LICENSE](LICENSE) (upstream keeps it in its Readme's "License" section and each file's header; there is no LICENSE file there).

\`android/app/build.gradle\` adds \`java/\` to the app's Java sources (\`java.srcDirs\`), so the library is compiled with the launcher. Nothing is downloaded
at build time. Only the files the launcher needs are kept, 4 files, $lines lines: \`BitBuffer\`, \`DataTooLongException\`, \`QrCode\`, \`QrSegment\`.
Left out: \`QrSegmentAdvanced\` (optimal segments, kanji; the files name it only in their documentation), \`package-info\`, the demo and the tests.

[QRCODEGEN.sha256](QRCODEGEN.sha256) lists every file with its SHA-256; \`peanuts/tests/test_qrcodegen_vendor.py\` fails when a file here is changed,
added or taken away. A newer commit comes only when someone runs \`sh peanuts/scripts/qrcodegen-vendor.sh <checkout> [<commit>]\`.
EOF
sed -i "s/^| \`qrcodegen\/\` |\(.*\)qrcodegen commit \`[0-9a-f]*\`/| \`qrcodegen\/\` |\1qrcodegen commit \`$short\`/" dm/third_party/README.md
echo "qrcodegen $short copied into $dst"
