# Userspace program loading and supervision

Program startup has three distinct implementations. The kernel creates init from a Limine module. Init launches early boot modules through the kernel loader capability. Once VFS, bootfs, and the userspace ELF loader are available, init and other clients load executable files through the `exec/loader@1.0/elf64` service.

Init also owns the current system-level supervisor. It starts foundational services in dependency order, waits for registry and VFS readiness, monitors process capabilities, and restarts every supervised child that exits.

## Implementation map

- [Startup records and runtime entry](startup-environment.md) describes init and ordinary startup records, capability slots, arguments, heap setup, and standard streams.
- [Loader protocol and client library](loader-protocol.md) covers discovery, `LOAD`, `RUN`, `CANCEL`, rights, temporary grants, and the client cache.
- [ELF preparation and address spaces](elf-loading.md) follows executable validation, load planning, mappings, runtime grants, and prepared-process ownership.
- [Init launch paths](init-launch-paths.md) compares boot-module launch, installed-program launch, registry bootstrap, device-manager launch, and rollback.
- [Supervision and restart](supervision.md) explains process states, readiness dependencies, worker events, generations, exit handling, and backoff.
- [System configuration and namespace transition](configuration-and-mounts.md) records YAML validation, configured mounts, root selection, and driver-catalog activation.
- [Concurrency, failure handling, and tests](concurrency-failures-and-tests.md) records serialization, cleanup, provider loss, current limitations, and coverage.

## Boundaries

The userspace loader prepares static ELF64 executables from filesystem file capabilities. It does not resolve paths, interpret scripts, load shared libraries, apply relocations, or provide shell process control. Init resolves paths and chooses capabilities before calling it.

The supervisor is a fixed state machine in `userspace/programs/init/src/supervisor.c`. It is not a general service manifest, dependency solver, or public supervision protocol. Driver supervision is a separate device-manager mechanism documented in [driver launch and supervision](../device-manager/driver-launch-and-supervision.md).

Kernel process state and joining are documented in [processes and ownership](../../core/execution/processes.md). The first process is documented in [initial userspace launch](../../kernel/userspace-launch.md).
