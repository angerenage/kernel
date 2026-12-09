# Image construction and command line

The build generates one `liestra-<arch>.iso` containing the kernel, Limine configuration, boot modules, and a separate FAT32 root filesystem. The responsible files are the root `meson.build`, `boot/limine.conf.in`, and `scripts/make_limine_image.sh`.

## Kernel and protocol configuration

`kernel/meson.build` links one freestanding, non-PIE `liestra-<arch>.elf`. The selected platform contributes its entry assembly and HAL objects at configure time. The linker uses `kernel/linker.ld`, a maximum page size of 4 KiB, and a SHA-1 build ID.

`boot/limine.conf.in` defines one default Limine entry with a three-second menu timeout. The kernel is staged inside the ISO as `kernel.elf`; the kernel path is `boot():/kernel.elf`. Meson substitutes the generated command line.

The image script pins Limine v12.9.3. Its comment records that v12.9.4 BIOS images hang under QEMU with SeaBIOS. The cached Limine checkout and build are keyed by architecture and target toolchain settings.

## Architecture image differences

x86_64 images contain both Limine BIOS and UEFI CD support, an x86_64 UEFI executable, and a small appended BIOS partition. The script runs Limine's BIOS deployment tool after `xorriso` creates the image.

AArch64, RISC-V, and LoongArch images contain the architecture UEFI executable and Limine UEFI CD image only. All images append the FAT32 root filesystem as a basic-data partition.

The root filesystem image is a fixed 64 MiB FAT32 image. Root-file destinations must be relative, may not contain `.` or `..` components, and are checked case-insensitively for collisions. The build does not calculate whether the selected files fit before `mcopy` runs.

## Boot modules

Every target in `userspace_boot_modules` becomes a `--module` argument. The script copies modules to `/modules/<basename>` in the ISO and rejects duplicate basenames. It appends a `module_path` and matching `module_string` for each file to the staged Limine configuration.

The init loader depends on one module being named `init.elf`. `boot_module_find()` accepts either this module string or the path basename. Programs in `userspace_root_programs` are not boot modules. They are copied to `bin/<target name>` in the FAT filesystem.

## Generated kernel options

Meson adds command-line tokens from these options:

| Build option | Generated token |
| --- | --- |
| `kernel_boot_debug` | `loglevel=debug` |
| `kernel_trace` | `kernel.trace=1` plus duration and transport |
| selftest autorun or nonempty suite | `kernel.selftest=1` |
| `kernel_selftests_suite` | `kernel.selftest.suite=<name>` |
| `kernel_selftests_iommu` | `kernel.selftest.iommu=<kind>` |

Meson rejects selftest run options when selftests are not compiled in. It validates the IOMMU expectation and rejects whitespace in a suite name. `scripts/build.sh` exposes the corresponding command-line switches.

## Runtime parsing

`kernel/src/boot/cmdline.c` treats space, tab, newline, and carriage return as separators. It has no quoting or escape syntax. `kernel_cmdline_option_value()` returns the first exact bare token or `name=value` token. An empty `name=` value is not accepted as an option value.

`kernel_cmdline_option_enabled()` treats a bare option as enabled. With a value, only `1`, `true`, `yes`, and `on` enable it. Matching is case-sensitive.

The kernel recognizes debug, log-level, selftest, selftest-suite, IOMMU selftest, and tracing names listed in `cmdline_token_recognized()`. Recognized tokens are removed from the initial userspace argument payload even if the current build does not act on them. Every unrecognized token is copied in order as a consecutive NUL-terminated string. No pointer vector or final extra terminator is included.

`test/boot/cmdline.c` covers filtering, token order, whitespace normalization, empty input, overflow-facing API validation, and short output buffers. `userspace/programs/init/test/arguments.c` verifies that init accepts exactly the advertised number of terminated strings and creates its pointer vector without copying their contents.

The payload layout and size checks are followed through [initial userspace launch](../kernel/userspace-launch.md).

`crash_server_url` is compile-time configuration rather than a kernel command-line option. Its URL fragment and QR use are documented in [crash output and final halt](../kernel/diagnostics/crash-output-and-halt.md).
