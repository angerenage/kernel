# Licensing

Copyright (c) 2025-2026 Liestra contributors.

Liestra is a multi-license project. The following grants apply to original Liestra material for which its contributors hold the necessary rights. Existing file-specific notices and third-party license terms take precedence.

## Kernel — GPL-2.0-only

The kernel implementation in `core/`, `kernel/`, `platforms/`, `firmware/`, `boot/`, and the corresponding private headers in `include/{core,kernel,hal,firmware,boot}/` is licensed under the GNU General Public License, version 2 only, except for third-party material identified below. The hosted test suite in `test/` is also GPL-2.0-only. See [the full license](LICENSES/GPL-2.0-only.txt).

The kernel is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY, without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Independent programs that use the public system call ABI and capability-based IPC are not intended to be considered derivative works of the kernel solely because of that interaction. This clarification does not extend to programs that incorporate GPL-covered kernel implementation code or otherwise constitute works derived from it. Such independent programs may use any license compatible with the code they actually incorporate.

## Shared code and userspace — BSD-3-Clause

Original Liestra material in `base/`, `include/base/`, `include/libc/`, `userspace/`, `scripts/`, `toolchain/`, `docs/`, the root build/configuration files and the project's third-party integration files is licensed under the [BSD 3-Clause License](LICENSES/BSD-3-Clause.txt).

This includes the shared libc, public ABI headers, userspace runtime, services, drivers and applications. These components retain their permissive license even when built into the GPL kernel, distribution of the combined kernel is governed by GPL-2.0-only.

## Third-party material

External sources, submodules, fonts and the separately built Limine bootloader retain their upstream licenses. In particular, `boot/limine/limine.h` is 0BSD and `third_party/qrcodegen/qrcodegen.{c,h}` is MIT. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and the original source notices. No upstream code is relicensed by this document.

`REUSE.toml` records path-based licensing metadata for the parent repository. It does not change third-party terms or annotate submodule contents.

## Distribution

Preserve applicable copyright and license notices when distributing source or binaries. Bootable images include notices in `/licenses` on the ISO filesystem and `/share/licenses` on the installed root filesystem. For a standalone kernel binary, provide the applicable licenses and notices alongside it.

For GPL-covered binaries, comply with GPLv2 section 3: provide the complete corresponding machine-readable source or use another method permitted by that section. The source must match the distributed binary and include applicable interface definitions and scripts used to control compilation and installation. A moving branch URL alone is not a substitute for corresponding source.
