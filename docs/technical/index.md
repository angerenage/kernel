# Technical documentation

These pages describe the behavior implemented by the current source. They distinguish guarantees, implementation details, and present limits. Start with the subsystem that owns the state or operation being studied, then use the linked boundary chapters when that path crosses layers.

## Reading paths

[System reading paths](reading-paths.md) provides short routes for boot, a service call, hardware discovery, memory and execution, and diagnostics. It is an orientation aid, not a second reference tree.

## Reference by ownership

### Core mechanisms

- [Core foundations](core/foundations.md) covers shared containers, spinlocks, lock classes, and CPU topology.
- [Memory](core/memory/index.md) covers physical allocation, memory objects, address spaces, faults, transfer, DMA, and cleanup.
- [Processes, threads, and synchronization](core/execution/index.md) covers ownership, contexts, scheduling, blocking, termination, and sleeping locks.
- [Capabilities and IPC](core/capability/index.md) covers authority objects, delegation, channels, calls, revocation, and teardown.
- [Signals and userspace upcalls](core/signals/index.md) covers signal state, waiters, handlers, upcall delivery, and interrupt-originated notifications.
- [Kernel time](core/time/index.md) covers monotonic counters, scheduler ticks, sleeps, and clock backends. This subsystem is explicitly provisional.

### Boot, kernel, and hardware

- [Boot implementation](boot/index.md) covers Limine input, CPU discovery, image construction, and command-line handling.
- [Firmware descriptions](firmware/descriptions.md) covers ACPI and Device Tree validation, traversal, capability views, and HAL consumers.
- [HAL and hardware translation](hal/overview.md) routes to CPU execution, paging, interrupts, IOMMUs, clocks, and small architecture support mechanisms.
- [Kernel integration](kernel/index.md) covers initialization order, first userspace launch, diagnostics, and bootstrap resource providers.

### Userspace infrastructure

- [Runtime and startup overview](userspace/runtime-and-startup.md) introduces executable entry, shared libraries, init, and image membership.
- [Runtime and client libraries](userspace/runtime/index.md) covers heap state, syscall wrappers, protocol clients, streams, and standard I/O.
- [Protocol implementation](userspace/protocols/index.md) explains conventions shared by userspace service protocols.
- [Program loading and supervision](userspace/program-loading/index.md) covers startup records, ELF loading, init launch paths, configuration, and restart.
- [Services overview](userspace/services.md) maps the implemented discovery, loading, storage, VFS, and input services.
- [Service registry](userspace/registry/index.md) covers advertisement, lookup, compatibility, watches, and cleanup.
- [Device manager](userspace/device-manager/index.md) covers device construction, resources, catalogs, binding, and supervision.
- [Block devices](userspace/block/index.md) covers sessions, transfer buffers, slices, byte ranges, and provider boundaries.
- [VFS and filesystem protocol](userspace/vfs/index.md) covers paths, mounts, opened nodes, bootfs, and root pivot.
- [Input and terminal services](userspace/input-and-terminal/index.md) covers logical input, aggregation, text conversion, terminal state, and TTY ownership.

### Build and verification

- [Build and test implementation](build-and-tests.md) describes the Meson graph, native tests, kernel selftests, and automated validation.
- [Testing and validation policy](../development/testing.md) explains what the project expects tests to establish.
