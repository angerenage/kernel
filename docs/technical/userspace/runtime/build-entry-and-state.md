# Build, entry, and retained state

`userspace/meson.build` builds the userspace runtime as static archives and links a copy into each executable. Ordinary programs link `userspace_crt` with `link_whole`, then link `userspace_runtime`, `userspace_libc`, `userspace_system`, and selected protocol libraries. Init omits the ordinary CRT and compiles `userspace/programs/init/src/init_crt0.c` instead.

## Executable layout

`userspace/linker.ld` fixes the ELF entry to `_start` and starts the link-time virtual layout at `0x10000`. It emits separate load segments for executable text, read-only data, and writable data plus BSS. Sections are aligned to 4 KiB. The build disables PIC and PIE and links without a hosted C runtime.

The link-time address and 4 KiB section alignment are file-format properties. The userspace ELF loader still validates every segment and constructs mappings at the process AddressSpace granule as described in [ELF preparation](../program-loading/elf-loading.md). The linker script alone does not guarantee that an image can be loaded on every platform.

On x86_64 the build also disables the red zone, requests stack realignment, and uses the small code model. The other architectures use their platform compiler configuration. Each executable includes only the platform-specific syscall stub and `setjmp` object selected by Meson.

## Ordinary entry sequence

`_start()` in `userspace/runtime/crt0.c` is called with a pointer to `struct process_startup_info` on the initial user stack.

1. Clear the linker-defined BSS interval.
2. Reject a missing or short header, an empty heap interval, or an invalid allocator capability.
3. Install the registry capability through `registry_set_capability()`.
4. Call `runtime_heap_init()` before any allocation.
5. Call `runtime_startup_unpack()` to validate the variable startup payload and allocate `argv`.
6. Transfer the three Stream IDs and working-directory ID into process-global client state.
7. Call `main(argc, argv, capc, capv)`.
8. Free the `argv` pointer vector and terminate the process with the returned value.

The argument strings and application capability array remain borrowed from the startup block. The runtime does not copy them. `runtime_startup_unpack()` in `userspace/runtime/startup.c` requires the capability array and argument bytes to be consecutive and to consume the exact record size. It also requires exactly `argc` terminated strings with no trailing bytes.

Invalid fixed startup data exits with `PROCESS_EXIT_SYSTEM_INVALID_STARTUP`. Allocation or heap initialization failure exits with `PROCESS_EXIT_SYSTEM_RUNTIME_INIT_FAILED`. There is no error return to the loader.

## Init entry

Init uses `struct init_startup_info`, validates its separate argument layout, and acquires the serial kernel resource before starting the heap. Its entry point creates a minimal `struct process_startup_info` only to call `runtime_heap_init()`. It does not initialize the ordinary registry, Stream, working-directory, or `argv` state.

The two records and the capability slots supplied to ordinary programs are detailed in [startup records](../program-loading/startup-environment.md).

## Retained process state

The shared libraries retain and own capability IDs rather than allocating wrapper objects:

- the registry state identifies the provider used by `userspace/runtime/registry.c` and caches its authenticated PID
- `working_directory_cap` in `userspace/runtime/filesystem.c` owns the installed startup directory grant
- `stdin_stream_cap`, `stdout_stream_cap`, and `stderr_stream_cap` in `userspace/system/display.c` own the installed startup Stream grants
- the heap retains the process AddressSpace grant and allocator grant

Each setter replaces its state under a subsystem lock and drops grants that are no longer installed. Installing an unchanged ID does not drop it, and duplicate standard Stream IDs are dropped only once. Standard Streams also provide an exchange operation that transfers the previous IDs back to the caller. The shell uses that operation while temporarily installing redirection Streams.

Continue with [heap allocation and growth](heap-and-allocation.md) or the [syscall ABI](syscall-abi-and-wrappers.md).
