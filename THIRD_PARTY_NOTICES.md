# Third-party notices

Liestra's own license grants do not replace third-party licenses. This inventory identifies the dependencies used by the build. Each component's Meson definition declares the upstream notices that the image packages. Keep this inventory current when updating dependencies.

| Component | License / selected terms | Use | Notice source |
| --- | --- | --- | --- |
| Project Nayuki QRCodeGen | MIT | Kernel crash QR codes | `third_party/qrcodegen/qrcodegen.c`, `qrcodegen.h` |
| Limine protocol header | 0BSD | Kernel boot ABI | `boot/limine/limine.h` |
| Limine bootloader | BSD-2-Clause and upstream third-party terms | Separate boot executable | `boot/limine/COPYING`, `boot/limine/LICENSE-3RDPARTY.md` (distributed as `3RDPARTY.md`) |
| libyaml | MIT | Userspace configuration | `third_party/libyaml/libyaml/License` |
| Mini-XML | Apache-2.0 | Userspace text input | `third_party/mxml/mxml/LICENSE`, `NOTICE` |
| utf8proc | MIT and Unicode data terms | Userspace text handling | `third_party/utf8proc/utf8proc/LICENSE.md` |
| uACPI | MIT | Userspace ACPI parser | `third_party/uacpi/uacpi/LICENSE` |
| FreeType | FTL (selected), plus applicable component terms | Userspace terminal | `third_party/freetype/freetype/LICENSE.TXT`, `docs/FTL.TXT`, BDF/PCF READMEs and embedded notices |
| Commit Mono font | OFL-1.1 | Userspace font | `third_party/commit_mono/commit_mono/LICENSE-FONT` |

The Limine notices are copied from the version pinned by `LIMINE_REF` in `scripts/make_limine_image.sh`, update them when that reference changes.

## FreeType

Liestra uses FreeType under the FreeType Project License (FTL), not the GPL alternative, to permit independent proprietary userspace software. Portions of this software are based on the work of the FreeType Team. Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org).

All rights reserved. See the shipped upstream copyright notices for the full range of applicable years and authors. FreeType also contains BDF/PCF and hash code under X-style terms, bundled zlib, and HarfBuzz-derived code under Old MIT terms. For notices without a standalone upstream file, the image packages the unmodified notice-bearing source file under `FreeType/notices/`.

## Build and test tools

External host tools such as LLVM/Clang, LLD, Meson, Ninja, QEMU, NASM, mtools, xorriso and Criterion are not shipped by the normal Liestra image build as standalone tools. If distributing them, associated firmware, or additional runtime code, review and include their own applicable notices and obligations.

## Binary distribution

The ISO contains the notices on its ISO filesystem under `/licenses` as well as in the FAT32 root filesystem under `/share/licenses`. For redistributions of individual binaries, include the notices relevant to the components contained in them. GPLv2 corresponding-source obligations are separate from these notices.
