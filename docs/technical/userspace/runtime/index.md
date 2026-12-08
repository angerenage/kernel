# Userspace runtime and client libraries

Every ordinary userspace executable links private copies of three shared layers. `userspace_system` contains the raw syscall boundary and typed kernel-capability wrappers. `userspace_runtime` contains protocol clients, startup support, diagnostics, streams, and standard I/O. `userspace_libc` contains the allocator and the freestanding C library subset.

These are static libraries, not resident services. Their state, locks, caches, and capability IDs are local to one process.

## Implementation map

- [Build, entry, and retained state](build-entry-and-state.md) covers executable layout, ordinary and init entry paths, startup data, and process-global runtime state.
- [Heap allocation and growth](heap-and-allocation.md) follows the initial arena, later Memory mappings, allocator metadata, locking, and retained resources.
- [Syscall ABI and system wrappers](syscall-abi-and-wrappers.md) describes the four architecture stubs, result envelope, validation, capability calls, and termination wrappers.
- [Protocol client conventions](protocol-clients.md) explains transport and protocol status, message construction, response validation, temporary grants, and client caches.
- [Streams and standard I/O](streams-and-stdio.md) covers startup Stream capabilities, `FILE`, VFS-backed files, offsets, locking, and the implemented libc limits.
- [Concurrency, failures, and tests](concurrency-failures-and-tests.md) collects shared-state invariants, diagnostic behavior, and present test coverage.

## Layer boundaries

The runtime does not provide a general object model for services. Each client builds the concrete protocol request defined by its service and calls a capability synchronously. Server behavior belongs to the service chapters, including [the registry](../registry/index.md), [VFS](../vfs/index.md), [block devices](../block/index.md), and [input and terminal services](../input-and-terminal/index.md).

Kernel capability-call blocking, cancellation, and provider teardown are documented in [channels and synchronous calls](../../core/capability/channels-and-calls.md). The userspace wrappers preserve those transport results. They do not retry a failed call or reconnect to a replacement provider unless a higher-level client implements that policy.

The exact startup-record construction and ownership rules are documented in [startup records and runtime entry](../program-loading/startup-environment.md). This chapter starts at the executable entry point and concentrates on the shared library implementation.
