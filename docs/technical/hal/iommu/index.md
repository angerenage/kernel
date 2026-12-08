# HAL IOMMU implementation

The IOMMU HAL turns firmware controller descriptions into isolated DMA translation spaces. It owns controller registers, source tables, command queues, I/O page tables, and hardware attachment state. `core/dma.c` owns source tokens, context allocation, device address spaces, bindings, and direct-DMA fallback.

## Implementation map

- [Discovery and source routing](discovery-and-routing.md) describes controller descriptors, ACPI and Device Tree enumeration, PCI requester routing, and direct fallback.
- [Translation formats and spaces](formats-and-spaces.md) describes reported geometry, page-table formats, context identifiers, allocation, and destruction.
- [Mapping and invalidation](mapping-and-invalidation.md) follows map, protect, unmap, large-leaf splitting, rollback, publication, and controller synchronization.
- [Attachment and isolation](attachment-and-isolation.md) follows source-table creation, translation activation, duplicate rejection, detachment, and blocking.
- [Portable DMA boundary](portable-dma-boundary.md) separates core address management, direct DMA, cache synchronization, bindings, and capability ownership from the HAL.
- [Intel VT-d and AMD IOMMU](x86.md) documents the two x86 backends and their firmware and hardware constraints.
- [Arm SMMUv3](aarch64.md) documents IORT and Device Tree routing, stream tables, stage 2 translation, and command completion.
- [RISC-V and LoongArch IOMMUs](riscv-and-loongarch.md) documents device directories, command queues, LoongArch slots, and current routing limits.
- [Concurrency, failures, and tests](concurrency-and-limits.md) collects serialization, fatal synchronization paths, implementation limits, and coverage.

## Layer boundary

`include/hal/iommu.h` defines controller discovery, immutable geometry, translation spaces, mapping operations, and attachments. `platforms/iommu_page_table.c` implements the shared hierarchy mutation engine. Architecture directories implement discovery, controller activation, source contexts, and invalidation.

Core Memory objects own mapped physical pages. Device AddressSpaces own placement and retain those Memory objects. The HAL owns translation tables but not the mapped pages. See [DMA and IOMMU mappings](../../core/memory/dma-and-iommu.md) for the portable object model and [HAL paging](../paging/index.md) for CPU translation, which is a separate subsystem.
