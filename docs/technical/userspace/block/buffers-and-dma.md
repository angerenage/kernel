# Transfer buffers and DMA ownership

Block data is not embedded in block protocol calls. The provider allocates a Memory object, maps or otherwise prepares it for its transport, delegates a Memory capability to the client, and assigns a session-local buffer ID. Transfers name that ID and an offset.

## Client allocation and mapping

`block_buffer_allocate()` in `userspace/lib/block/src/block.c` follows this path:

1. Send `BLOCK_OP_ALLOCATE_BUFFER` with a nonzero requested size.
2. Require an exact response with a nonzero buffer ID, a valid Memory capability, a zero reserved field, and an actual size at least as large as requested.
3. Obtain the caller's process AddressSpace capability through `process_self_info()`.
4. Map the complete Memory read-write with automatic placement.
5. Retain the Memory, AddressSpace, and Mapping capabilities in `struct block_buffer`.
6. If process lookup or mapping fails, drop local state and ask the provider to release the buffer.

The provider delegates Memory with `BLOCK_BUFFER_RIGHTS`. This includes `CAP_MAP` and `CAP_DELEGATE`. A client can delegate buffer memory to another process, but the buffer ID remains usable only through the original nondelegable session. Normal provider release revokes the provider's client Memory grant, including its delegated descendants.

## ATA buffer chain

ATA-family block providers use `ata_buffer_allocate()` in `userspace/lib/ata/src/transport.c`. That asks the AHCI transport session to allocate a buffer. `dispatch_allocate()` in `userspace/programs/ahci_driver/src/transport.c` calls `ahci_dma_buffer_allocate()`.

The resulting ownership chain is:

1. AHCI allocates Memory from its allocator.
2. AHCI maps the Memory into its process AddressSpace and its device AddressSpace.
3. AHCI delegates the Memory to the SATA or SATAPI process and records an AHCI session buffer ID.
4. The ATA library maps the same Memory into the SATA or SATAPI process.
5. The block provider delegates that Memory again to the final block client and records a block session buffer ID.
6. The block client maps the same Memory into its process.

ATA commands name the AHCI buffer ID and offset. AHCI uses its retained device Mapping for DMA. The block provider limits requested allocation to `transport->max_transfer_size`. The AHCI allocator rounds the physical allocation and mappings up to its alignment, so the returned size can exceed the block client's request.

IOMMU attachment, device mappings, cache synchronization, and direct-DMA fallback are described in [DMA and IOMMU mappings](../../core/memory/dma-and-iommu.md) and the [portable DMA boundary](../../hal/iommu/portable-dma-boundary.md).

Drivers can release completed transfer buffers while their DMA source remains attached. They unmap a device range only after the corresponding command or transfer can no longer reference it. Driver shutdown instead stops the complete DMA engine before declaring the binding quiescent and detaching the source. AHCI applies the transition after every active port has stopped. xHCI applies it after the controller has halted and PCI bus mastering has been disabled.

## USB storage buffers

`dispatch_allocate()` in `userspace/programs/usb_storage_driver/src/service.c` allocates ordinary Memory from `runtime_heap_memory_allocator_cap`, rounds the allocation to `runtime_heap_granule`, maps it into the USB storage process, and delegates it to the client. It reports the requested size rather than the rounded allocation size.

The USB provider does not map this Memory into an xHCI device AddressSpace. `transfer()` in `userspace/programs/usb_storage_driver/src/bot.c` copies outgoing data into USB transport request payloads and copies incoming response payloads back into the block buffer. Transfers are split into `USB_TRANSPORT_MAX_TRANSFER`, currently 4096-byte, capability messages.

The comment in `runtime/block.h` calls the storage directly usable by the provider's DMA engine. Current USB storage demonstrates that the concrete guarantee is provider usability, not direct hardware DMA mapping of every returned Memory object.

## Release ordering

`block_buffer_release()` performs local cleanup first:

1. Unmap the client Mapping.
2. Drop the AddressSpace grant.
3. Drop the Memory grant.
4. Send `BLOCK_OP_RELEASE_BUFFER` with the buffer ID when the session is still available.
5. Reset the local structure.

Provider release revokes its client Memory grant before releasing transport state. USB then unmaps its mapping and drops its Memory grant. ATA calls `ata_buffer_release()`, which unmaps and drops the ATA process grants and sends the AHCI release. AHCI revokes its delegated Memory grant, unmaps the CPU and device mappings, and drops the Memory grant.

Normal session cleanup applies the same provider-side release to every active buffer. Closing a session before calling `block_buffer_release()` leaves the client's local Mapping outside the shared library's control. The Mapping can retain Memory after provider buffer state is gone, but its old buffer ID cannot be used for I/O.

Continue with [transfers and byte ranges](transfers-and-byte-ranges.md) or [provider failure behavior](concurrency-failures-and-tests.md).
