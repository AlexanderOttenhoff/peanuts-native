# qrcodegen: the QR code encoder for the phone viewer's pairing code

<!-- PEANUTS: this folder is Peanuts Native's; upstream Banana Native has none of it. Written by peanuts/scripts/qrcodegen-vendor.sh: do not edit by hand. -->

Settings › Screens › Companion on another device shows a QR code (`pncompanion://<address>:<port>/v1?k=<code>`) that a phone viewer scans once
(dev.peanuts.PhoneLink). The code is drawn with the Java library of [Project Nayuki's QR Code generator](https://github.com/nayuki/QR-Code-generator),
package `io.nayuki.qrcodegen`. Upstream: `java/src/main/java/io/nayuki/qrcodegen/` at commit `9a217d443937f60cc56c1458c39a211d7f2d3af5` (`9a217d4`), **unmodified**. License: MIT, see
[LICENSE](LICENSE) (upstream keeps it in its Readme's "License" section and each file's header; there is no LICENSE file there).

`android/app/build.gradle` adds `java/` to the app's Java sources (`java.srcDirs`), so the library is compiled with the launcher. Nothing is downloaded
at build time. Only the files the launcher needs are kept, 4 files, 1318 lines: `BitBuffer`, `DataTooLongException`, `QrCode`, `QrSegment`.
Left out: `QrSegmentAdvanced` (optimal segments, kanji; the files name it only in their documentation), `package-info`, the demo and the tests.

[QRCODEGEN.sha256](QRCODEGEN.sha256) lists every file with its SHA-256; `peanuts/tests/test_qrcodegen_vendor.py` fails when a file here is changed,
added or taken away. A newer commit comes only when someone runs `sh peanuts/scripts/qrcodegen-vendor.sh <checkout> [<commit>]`.
