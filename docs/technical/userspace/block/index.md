# Userspace block devices

The shared block interface is a userspace capability protocol. Storage providers publish a `block` resource on a device-manager child. Consumers open a provider session, request provider-owned transfer buffers, and issue synchronous whole-block operations. `userspace/lib/block/src/block.c` adds geometry validation and arbitrary byte-range helpers on top of that protocol.

The interface does not discover devices through the service registry and does not expose files. Device discovery and driver binding belong to the device manager. Filesystem drivers consume block devices and publish the separate raw filesystem protocol.

## Implementation map

- [Protocol and device resources](protocol-and-resources.md) describes messages, device-manager publication, geometry, rights, and feature flags.
- [Sessions and restricted slices](sessions-and-slices.md) covers open state, client isolation, capability topology, partition slices, and lifetime transitions.
- [Transfer buffers and DMA ownership](buffers-and-dma.md) follows memory allocation, mappings, buffer identifiers, ATA DMA, USB copies, and reclamation.
- [Transfers and byte ranges](transfers-and-byte-ranges.md) explains whole-block calls, partial-block read-modify-write, limits, flush, and partial failure.
- [Providers and consumers](providers-and-consumers.md) compares SATA, SATAPI, USB storage, partitioning, and FAT32 at the shared-interface boundary.
- [Concurrency, failures, and tests](concurrency-failures-and-tests.md) records serialization, rollback, provider loss, fixed capacities, and coverage.

## Primary interfaces

The public contract and client state are in `userspace/include/runtime/block.h`:

- `struct block_device` retains a device root, a session capability, immutable session geometry, and flags.
- `struct block_buffer` retains the provider buffer ID, the delegated Memory capability, the client's AddressSpace capability, the Mapping capability, and the mapped address.
- `enum block_op` defines root operations and session operations in one request namespace.

The portable client implementation is `userspace/lib/block/src/block.c`. The two current provider implementations are `userspace/lib/ata/src/block_service.c` and `userspace/programs/usb_storage_driver/src/service.c`.

## Boundaries

The protocol's block indices and sizes are logical device units. It does not define hardware command formats, queueing, retries, cache policy, or media-error recovery. Current providers execute one request at a time and report either the complete requested block count or an error.

See the [device manager](../device-manager/index.md), [capability and IPC](../../core/capability/index.md), [memory subsystem](../../core/memory/index.md), [portable DMA boundary](../../hal/iommu/portable-dma-boundary.md), and [VFS](../vfs/index.md) chapters for surrounding mechanisms.
