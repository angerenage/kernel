# Init launch paths

`userspace/programs/init/src/launcher.c` implements two launch families. Bootstrap launch reads Limine modules through kernel capabilities and uses the kernel ELF loader. Installed launch opens `/bin` through VFS and uses the userspace loader service.

## Registry bootstrap

The registry must exist before ordinary service discovery. `bootstrap_launch_registry()` creates a Signal, launches `registry.elf` from the boot-module provider, and passes:

- init's PID as the only argument
- a Signal grant with `CAP_SIGNAL`
- serial-backed stdout and stderr

Init waits synchronously for a message from the exact launched registry PID and accepts the capability ID in payload argument zero as its registry client grant. It then transfers that ID into the synchronized runtime registry state.

The registry handshake and grant construction are documented in [registry startup](../registry/startup-and-server.md).

## Bootstrap modules

`bootstrap_launch_internal()` follows this sequence:

1. Acquire kernel loader and boot-module providers from the aggregate kernel resource.
2. Resolve the named module.
3. Ask the kernel loader to create the process and load the image.
4. Drop temporary module, loader, and AddressSpace grants.
5. Query the new PID.
6. Delegate allocator and registry authority.
7. Select input and output Streams.
8. Delegate application capabilities directly to the new PID.
9. Serialize `struct process_startup_info`, capability IDs, and arguments.
10. Call `process_run()` and drop the returned main-thread grant.

The allocator grant includes delegation. The registry grant is a peer grant with call, delegate, and peer-delegate rights. These broader bootstrap rights let foundational programs such as the userspace loader supply restricted runtime grants to their own children.

If the caller requests a process capability, init retains it for supervision. Otherwise the helper detaches the process and drops control. Registry startup retains process authority so the main supervisor can monitor and restart it.

## Installed executables

`installed_launch_internal()` builds `/bin/<file_name>` and rejects names containing a slash. It then:

1. Acquires VFS from the registry.
2. Opens the executable file with read and delegate rights.
3. Calls `program_load("elf64", ...)`.
4. Acquires optional terminal or TTY input for init with delegation authority.
5. Acquires terminal output, falling back to init's serial Stream only when the terminal service is not found.
6. Builds ordered `struct program_capability_argument` entries.
7. Calls `program_run()` and drops the returned main-thread grant.
8. Returns the process capability to the supervisor.

The userspace loader, not init, adds the child's restricted registry and allocator grants. Init supplies standard resources and program-specific capabilities.

## Standard stream variants

Bootstrap and installed helpers provide three variants:

- no standard input for background services
- terminal input for the TTY-session process
- TTY-session input and delegatable output for the interactive shell

Bootstrap output is delegated directly to the target PID. Installed launch passes source grants to `program_run()`, which delegates them to the prepared process. Stdout and stderr refer to the same source Stream but become separate child grants in the installed path.

## Device-manager launch

`device_manager_launch()` in `userspace/programs/init/src/device_manager.c` is specialized. It opens `/boot/device_manager.elf` through VFS and sends a manually constructed `LOAD` call to the userspace loader. The path resolves through the initial bootfs root before pivot and through bootfs remounted at `/boot` afterward. It then calls the common `program_run()` helper with:

- init arguments
- optional ACPI, Device Tree, DMA, and x86 I/O-port resources
- required interrupt and memory-allocator authority
- terminal or serial output

The function distinguishes loader or VFS unavailability from a failed launch. The supervisor leaves the process stopped while dependencies are unavailable and retries hard failures with backoff.

## Rollback

Bootstrap failure after process creation calls `rollback_bootstrap_process()`. It drops thread and AddressSpace grants, kills the process, waits for destruction, and drops process control if waiting itself fails.

Installed launch calls `program_cancel()` while a prepared load remains. If a process was returned but later cleanup fails, it kills and waits for that process. Temporary VFS, executable, input, and output grants are dropped during cleanup.

The loader client revokes capability arguments when the `RUN` call fails before success. Once `RUN` succeeds, the target owns them. Init has no transaction that can undo external work performed by a process after its main thread starts.

Continue with [supervision](supervision.md) or [startup records](startup-environment.md).
