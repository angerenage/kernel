# Kernel resource providers

The kernel resource providers expose boot-retained data and small hardware authorities that init needs before ordinary userspace discovery exists. They are kernel capability handlers in `kernel/src/capability/`. They do not use the userspace registry and do not create pending IPC calls.

## Implementation map

- [Resource directory and grants](directory-and-grants.md) covers the aggregate capability, enumeration, acquisition, rights, initialization, and rollback.
- [Boot modules](boot-modules.md) covers stable module identities, lookup, reads, mappings, retained backing, and bootfs integration.
- [Framebuffer resource](framebuffer.md) covers geometry, pixel format, physical backing, writable mappings, and lifetime.
- [Serial and x86 I/O ports](serial-and-io-ports.md) covers raw output, range derivation, direct operations, process mappings, and revocation.
- [Concurrency, limits, and tests](concurrency-limits-and-tests.md) records shared invariants, allocation and response failures, current constraints, and coverage.

The represented objects use the common kernel-provider machinery documented in [kernel capability providers](../../core/capability/kernel-providers.md). Memory and Mapping lifetimes are documented in the [core memory chapter](../../core/memory/index.md). The architecture support below these providers is documented in [HAL support mechanisms](../../hal/support/index.md).

## Scope

`kernel_capability_init()` initializes the following provider roots in `kernel/src/capability/capability.c`:

1. memory allocator
2. DMA and interrupts
3. ACPI and Device Tree
4. x86 I/O ports when built for x86_64
5. serial, loader, boot-module, and framebuffer providers
6. the aggregate kernel-resource directory

The memory, DMA, interrupt, firmware, and loader providers are documented in their subsystem chapters. This chapter focuses on the smaller providers and the directory that connects them to init.

The directory grant is created only for the initial process by `kernel_launch_init_process()` in `kernel/src/init.c`. Init acquires narrower provider grants and delegates selected resources to early services. There is no global namespace lookup for this bootstrap capability.

The userspace VFS remains independent. Bootfs converts module capabilities into filesystem objects, while the VFS only mounts and routes those objects. See [bootfs and root pivot](../../userspace/vfs/bootfs-and-root-pivot.md).
