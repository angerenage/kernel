# Liestra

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

## Get started

Clone the repository with its pinned third-party sources, then build and boot the default target:

```sh
git clone --recurse-submodules https://github.com/angerenage/liestra.git
cd liestra
bash scripts/build.sh --arch x86_64
bash scripts/run.sh --arch x86_64
```

For another architecture or a build of every supported target, see [Build, run, and test](#build-run-and-test).

`--recurse-submodules` downloads the required sources while cloning. To initialize submodules in a project that has already been cloned, run:

```sh
git submodule update --init --recursive
```

The build produces `build-x86_64/kernel/kernel.elf` and `build-x86_64/kernel.iso`.

## Dependencies

Install these tools before building:

- **Build tools:** Bash, Git, Make, Meson, and Ninja.
- **LLVM toolchain:** Clang, LLD, `llvm-ar`, `llvm-strip`, `llvm-objcopy`, `llvm-objdump`, and `llvm-readelf`.
- **Image tools:** mtools, including `mcopy`, `mformat`, and `mmd`, plus `truncate` and xorriso.

To run an image, install the QEMU system emulator for the target architecture. Hosted tests also require Criterion. The build scripts report missing tools and provide the complete option reference:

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

## Documentation

- [Project documentation](docs/index.md) is the main entry point.
- [Technical documentation](docs/technical/index.md) describes the current implementation.
- [System reading paths](docs/technical/reading-paths.md) connect common boot, service, hardware, and failure flows.
- [Build and test implementation](docs/technical/build-and-tests.md) explains the build graph, test boundaries, and selftests.
- [Architecture](docs/architecture/principles.md) and [development guidance](docs/development/testing.md) explain the intended design and validation practices.
