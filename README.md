# Liestra

[![CI](https://github.com/angerenage/liestra/actions/workflows/ci.yml/badge.svg)](https://github.com/angerenage/liestra/actions/workflows/ci.yml)
[![Kernel license: GPL-2.0-only](https://img.shields.io/badge/kernel-GPL--2.0--only-blue.svg)](LICENSE.md#kernel--gpl-20-only)
[![Userspace license: BSD-3-Clause](https://img.shields.io/badge/userspace-BSD--3--Clause-blue.svg)](LICENSE.md#shared-code-and-userspace--bsd-3-clause)

<p align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/liestra-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/liestra-light.svg">
  <img alt="Liestra" src="docs/assets/liestra-light.svg" width="320">
</picture>
</p>

Liestra is an experimental microkernel project targeting `x86_64`, `aarch64`, `riscv64`, and `loongarch64`.

My goal is to build a *pragmatic* and portable system that limits the complexity and dependencies between its components while leaving as much freedom as possible in their implementation. The microkernel architecture is a means to achieve this, rather than a set of constraints to follow at all costs (hence the *pragmatic* side).

The project uses Meson to build bootable Limine images and runs in QEMU and on *some* physical `x86_64` machines.

The [architectural documentation](docs/architecture/principles.md) explains these choices and the reasoning behind them.

## Current state

Liestra can boot into an interactive command-line environment, discover hardware, load drivers and services, access files on storage devices, and execute userspace programs.

The system currently provides:

- Multicore scheduling, process isolation, and virtual memory management.
- Capability-based resource access and inter-process communication.
- Userspace service discovery, driver management, and process supervision.
- PCI, USB, and SATA support, with storage and input device drivers.
- A virtual filesystem with FAT32 read and write support.
- A graphical text terminal and a shell with pipelines, redirections, and basic utilities.

Development is supported by automated builds, native tests, and kernel selftests across the four target architectures. The system remains experimental, with hardware compatibility and implementation limits varying across architectures.

## Get started

Clone the repository with its pinned third-party sources, then build and boot the default target:

```sh
git clone --recurse-submodules https://github.com/angerenage/liestra.git
cd liestra
bash scripts/build.sh --arch x86_64 --no-tests
bash scripts/run.sh --arch x86_64
```

For another architecture or a build of every supported target, see [Build, run, and test](#build-run-and-test).

`--recurse-submodules` downloads the required sources while cloning. To initialize submodules in a project that has already been cloned, run:

```sh
git submodule update --init --recursive
```

The build produces `build-x86_64/kernel/liestra-x86_64.elf` and `build-x86_64/liestra-x86_64.iso`. Other targets use their architecture name in the same paths.

## Local system configuration

The tracked `userspace/config/system.yaml` is the default system configuration and selects the QWERTY keyboard layout. To use personal settings without modifying a tracked file, copy it to `userspace/config/system.local.yaml` and edit the copy:

```sh
cp userspace/config/system.yaml userspace/config/system.local.yaml
```

Meson embeds `system.local.yaml` as `/boot/system.yaml` when it exists, otherwise it embeds the tracked default. The local file is ignored by Git. Run `build.sh` again after creating, changing, or removing it so Meson reconfigures the image.

## Dependencies

Install these tools before building:

- **Build tools:** Bash, Git, a host C compiler and development headers, Make, Meson, Ninja, `pkg-config`, Autoconf, and Automake.
- **LLVM toolchain:** Clang, LLD, `llvm-ar`, `llvm-strip`, `llvm-objcopy`, `llvm-objdump`, and `llvm-readelf`.
- **Generation and image tools:** Python 3; mtools, including `mcopy`, `mformat`, and `mmd`; `truncate`; and xorriso.
- **x86_64 image builds:** NASM, required by Limine.

These are tool and command names, not distribution-specific package names. Use the package search of your distribution to install the package that provides each listed command or library header. `bash` and `coreutils` (for `truncate`) are normally part of a base installation.

To run an image, install the QEMU system emulator for the target architecture. Hosted tests are optional and require Criterion, omit `--no-tests` when configuring a test build. The build scripts report missing tools and provide the complete option reference:

```sh
bash scripts/build.sh --help
bash scripts/run.sh --help
```

## Build, run, and test

Choose one of the supported target names: `x86_64`, `aarch64`, `riscv64`, or `loongarch64`.

By default, `build.sh` configures Meson and compiles the selected target. Use the action flags when those steps need to be separate:

| Option | Meaning |
|---|---|
| `--setup` or `-s` | Configure or update the Meson build directory without compiling. |
| `--compile` or `-c` | Compile an existing configured build directory. |
| `-sc` | Run setup and compile explicitly. Omitting both action flags has the same effect. |

```sh
# Configure only, then compile later.
bash scripts/build.sh --arch x86_64 -s
bash scripts/build.sh --arch x86_64 -c

# Build every supported target in parallel.
bash scripts/build.sh --all

# Run hosted tests for the current machine architecture. -t is the short form
# of --test. Use --test-name to select one test.
bash scripts/run.sh -t
bash scripts/run.sh -t --test-name pmm

# Build and run a selected in-kernel selftest suite.
bash scripts/build.sh --arch x86_64 --kernel-selftests-suite address_space
bash scripts/run.sh --kernel-selftest --arch x86_64 --headless
```

Non-`x86_64` QEMU targets need UEFI firmware. The run script searches common installation locations and accepts `QEMU_FIRMWARE_DIR` when your firmware lives elsewhere.

## Crash diagnostics

Kernel crash frames can be inspected using the [Liestra crash decoder](https://angerenage.fr/crash).

The decoder provides a readable representation of the captured machine state, including registers, fault information, and stack traces. When matching debug symbols are available, stack addresses can also be resolved to functions and source locations.

## Source map

- `base/` contains shared freestanding utilities and contracts.
- `core/` implements portable kernel mechanisms such as memory, execution, capabilities, and signals.
- `boot/`, `firmware/`, `platforms/`, and `kernel/` adapt the machine environment, translate hardware operations, and assemble the live kernel.
- `userspace/` contains the runtime, services, drivers, and programs.
- `test/` contains hosted tests and mocks.

For more details, see the [Layers](docs/architecture/layers.md) documentation.

## Licensing

The kernel is licensed under GPL-2.0-only, shared code and userspace are licensed under BSD-3-Clause. Third-party components retain their own licenses. See [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Documentation

- [Project documentation](docs/index.md) is the main entry point.
- [Technical documentation](docs/technical/index.md) describes the current implementation.
- [System reading paths](docs/technical/reading-paths.md) connect common boot, service, hardware, and failure flows.
- [Build and test implementation](docs/technical/build-and-tests.md) explains the build graph, test boundaries, and selftests.
- [Architecture](docs/architecture/principles.md) and [development guidance](docs/development/testing.md) explain the intended design and validation practices.
