# Userspace VFS and filesystem protocol

The VFS is a single userspace service that owns the global mount table and resolves absolute paths. It does not implement file storage. Raw filesystem services implement files, directories, and persistent mutations through the protocol in `userspace/include/protocol/filesystem.h`.

Opened files bypass the VFS after lookup. Opened directories remain VFS objects so relative operations can cross later mount boundaries without exposing mount topology to raw providers.

## Implementation map

- [Filesystem and VFS protocols](protocol-and-rights.md) describes operations, status handling, capabilities, and rights.
- [Startup and server state](startup-and-server.md) covers init ordering, registry advertisement, dispatch, and process restart.
- [Paths and namespace routing](paths-and-routing.md) covers validation, directory-relative resolution, mount selection, and raw delegation.
- [Mount lifecycle](mount-lifecycle.md) covers root and nested mounts, synthetic mount points, unmount, and retained handles.
- [Opened nodes and operations](opened-nodes-and-operations.md) follows file and directory capability transfer, enumeration, mutation, and cleanup.
- [Bootfs and root pivot](bootfs-and-root-pivot.md) explains the boot namespace, configured filesystems, pivot ordering, and rollback.
- [Concurrency, failures, and tests](concurrency-failures-and-tests.md) records serialization, rollback limits, provider loss, implementation constraints, and coverage.

## Boundaries

The VFS stores mount paths, cached root metadata, and state for opened VFS directories. It delegates file I/O and raw directory mutations to filesystem providers. It does not parse FAT, read boot modules, discover block devices, or supervise filesystem drivers.

See the [registry](../registry/index.md), [device manager](../device-manager/index.md), [capability and IPC](../../core/capability/index.md), and [userspace launch](../../kernel/userspace-launch.md) chapters for those surrounding mechanisms.
