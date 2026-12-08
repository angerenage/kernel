# Userspace runtime and system startup

Userspace programs are separate freestanding ELF executables. They link static copies of the libc subset, syscall wrappers, and the runtime helpers selected by their Meson target. Runtime state and caches are therefore private to each process.

## Reading this area

This page explains the two executable entry paths and image membership. Continue with [runtime and client libraries](runtime/index.md) for shared process code, then [program loading and supervision](program-loading/index.md) for process creation and init policy. [Userspace services](services.md) maps the providers that startup brings online. [Build and test implementation](../build-and-tests.md) describes executable targets and image membership.

## Ordinary entry

The ordinary `_start()` in `userspace/runtime/crt0.c` clears BSS, validates `struct process_startup_info`, initializes the heap, unpacks arguments and capabilities, installs standard streams and the working directory, then calls `main()`.

The first four startup capability slots are standard input, output, error, and working directory. Remaining capabilities become `capv`. Argument strings stay in the copied startup block while the runtime allocates the `argv` pointer array.

Returning from `main()` calls `process_exit()`. Invalid startup data and runtime initialization failure use reserved system exit codes.

## Init entry

`init.elf` uses `userspace/programs/init/src/init_crt0.c` because the kernel supplies `struct init_startup_info`. That record contains the initial heap, memory-allocator root, aggregate kernel-resource capability, and command-line arguments.

Init bootstraps the registry, bootfs, VFS, loader, device manager, optional framebuffer terminal, firmware parser, configured filesystems, and interactive services. It also owns the current fixed system supervisor. The detailed sequence belongs to the [program-loading chapter](program-loading/index.md), not the shared runtime.

## Image membership

`userspace/meson.build` distinguishes programs embedded as Limine modules from programs and data copied into the generated root filesystem. A program can be built without being included in either image set.
