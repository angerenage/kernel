# Build and test implementation

Meson composes the kernel, userspace, boot image, native tests, and optional in-kernel tests from one configured target platform.

## Build graph

The root `meson.build` loads sources in dependency order: `base`, `core`, `boot`, `firmware`, one platform, third-party libraries, userspace, then kernel integration. The final `liestra-<arch>.elf` is a single freestanding executable containing all kernel-side components.

Userspace programs are separate freestanding ELF executables. They link static copies of the userspace runtime, libc subset, system wrappers, and selected protocol clients. The image target passes boot programs as Limine modules and packages root programs and configuration into the generated filesystem.

The target architecture is a configure-time string. Unsupported platform names fail when Meson cannot enter the corresponding platform directory. Cross tools are configured under `toolchain/meson/`.

## Native tests

Userspace programs declare their focused Criterion tests in their own `meson.build` files beside local `test/` directories. The root collects those declarations before `test/meson.build` supplies Criterion, shared native libraries, mocks, and final test registration. Shared kernel, runtime, platform, and third-party test sources remain under `test/`.

Hosted tests build production sources with controlled substitutes for HAL, boot, display, heap, syscall, or protocol dependencies where isolation requires them. They verify deterministic component behavior but do not claim to reproduce target-process execution or kernel IPC. QEMU integration tests and kernel selftests cover those boundaries.

The `tests` option controls these targets and defaults to enabled. `test_sanitizers` adds AddressSanitizer and UndefinedBehaviorSanitizer and is rejected unless native tests are enabled.

## Kernel selftests

`kernel_selftests` compiles suites from `kernel/test/selftests/` into `liestra-<arch>.elf` and also enables core lock debugging. The runner in `kernel/test/selftest.c` selects suites from command-line settings. `kernel_selftests_autorun` and related Meson options add those settings to the generated Limine command line.

Selftests run after the scheduler, capabilities, and kernel capability providers are initialized, but before the normal periodic clock and init process start. `kernel_main()` launches the runner on a joinable kernel thread, yields until it is reap-safe, joins it, and reclaims it. A failed suite stops boot through `boot_fail()`. A successful run reports runner reclamation and returns to ordinary boot. The QEMU harness requires both the passing result and the reclamation marker, so a teardown failure cannot be mistaken for success.

## Continuous validation

The workflows in `.github/workflows/` are the authoritative automated entry points. Build scripts under `scripts/` create images and run QEMU-based checks. The existence of a test target documents exercised behavior, but does not make untested error cases or platform combinations guaranteed.

Development expectations are described separately in [testing and validation](../development/testing.md).
