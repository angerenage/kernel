# Userspace services

Userspace providers define typed request formats over kernel capability calls. The registry handles service discovery. The device manager handles hardware-device construction and driver binding. Neither component proxies later protocol calls.

Shared framing, authority transfer, reply validation, server loops, and protocol organization are documented in [userspace protocol implementation](protocols/index.md).

Use this page to orient a service path. The linked subsystem chapters are the source of record for protocol and lifecycle details.

## Service map

- [Program loading and supervision](program-loading/index.md) covers early boot-module launch, the installed ELF loader, init dependencies, configuration, and restart.
- [Service registry](registry/index.md) covers advertisement, version matching, lookup, watches, and capability grants.
- [Device manager](device-manager/index.md) covers firmware-derived devices, resources, catalogs, driver binding, and supervision.
- [Block devices](block/index.md) covers provider roots, sessions, transfer buffers, restricted slices, and shared byte-range helpers.
- [VFS and filesystem protocol](vfs/index.md) covers the global mount table, path routing, raw filesystem delegation, bootfs, and root pivot.
- [Input and terminal services](input-and-terminal/index.md) covers logical input aggregation, keyboard and text state, terminal rendering, and TTY ownership.

## Discovery paths

Registry discovery returns a capability grant for a named and versioned service. The client then calls the provider directly.

Device discovery begins with firmware parser output. The device manager retains device metadata and resource capabilities, selects a catalog declaration, then starts the chosen process with a direct device grant. A bound provider can declare children, including storage or input resources, which later services consume through their own protocols.

## Startup composition

Init launches foundational services from boot modules before the installed filesystem is available. Bootfs exposes those modules through the filesystem protocol. VFS mounts bootfs as the initial root. After a configured filesystem becomes ready, init changes the namespace root and loads installed configuration and programs through VFS.

This documentation treats filesystem services as replaceable protocol providers. It documents bootfs only at the boot-module boundary and does not depend on FAT32 or another filesystem implementation.

The architectural distinction between discovery and service protocols is described in [service and device discovery](../../architecture/service-discovery.md).
