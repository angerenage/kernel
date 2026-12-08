# System reading paths

These routes connect the subsystem reference chapters around common questions. They do not replace the ownership-oriented index. Stop at the chapter that owns the detail you need, then follow its boundary links only when the operation leaves that subsystem.

## Boot to ordinary services

Start with [boot implementation](boot/index.md) for Limine input, image construction, and CPU discovery. Continue with [kernel integration](kernel/index.md) for initialization, bootstrap resources, and the first process. Then use [runtime and system startup](userspace/runtime-and-startup.md) and [program loading and supervision](userspace/program-loading/index.md) for init, the early service set, the filesystem transition, and ongoing restart.

## A userspace service call

Begin at [runtime and client libraries](userspace/runtime/index.md) for syscall wrappers and client-side validation. [Capabilities and IPC](core/capability/index.md) explains the kernel transport, rights checks, queuing, cancellation, and provider teardown. [Userspace protocol implementation](userspace/protocols/index.md) covers the conventions above that transport. Finish in the chapter for the concrete provider, such as the [registry](userspace/registry/index.md), [VFS](userspace/vfs/index.md), or [block service](userspace/block/index.md).

## Hardware discovery to a driver

[Firmware descriptions](firmware/descriptions.md) covers the immutable data retained from boot. [HAL and hardware translation](hal/overview.md) explains how architecture backends turn that data into CPU, interrupt, paging, and IOMMU operations. [The device manager](userspace/device-manager/index.md) then turns parsed descriptions and delegated resources into device records, driver bindings, and direct driver capabilities. Follow the [block](userspace/block/index.md) or [input and terminal](userspace/input-and-terminal/index.md) chapter for the principal current consumers.

## Memory, execution, and asynchronous work

Read [memory](core/memory/index.md) for ownership and projections of physical storage. [Processes, threads, and synchronization](core/execution/index.md) follows the execution contexts that use those projections. [Signals and userspace upcalls](core/signals/index.md) adds event publication, blocking waits, and handler delivery. [Kernel time](core/time/index.md) connects scheduler ticks to deadlines and sleeping. The [HAL overview](hal/overview.md) supplies the architecture-specific transition, timer, and page-table details.

## Failures and diagnostics

Each subsystem ends its map with its concurrency, cleanup, limits, and test page. Use that page for local invariants and present constraints. For a system failure path, [kernel diagnostics and crash handling](kernel/diagnostics/index.md) follows crash ownership through record capture, output, and halt. [Build and test implementation](build-and-tests.md) connects native tests, kernel selftests, and automated validation.
