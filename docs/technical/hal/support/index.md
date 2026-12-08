# HAL support mechanisms

This chapter covers the small HAL interfaces not owned by the CPU execution, paging, interrupts, IOMMU, or clock chapters.

## Implementation map

- [Serial console](serial-console.md) covers discovery, early mappings, normal writes, emergency output, and architecture differences.
- [Cache maintenance](cache-maintenance.md) covers DMA ownership transfer, executable visibility, cross-CPU completion, and backend constraints.
- [I/O-port permissions and halt](io-ports-and-halt.md) covers x86 TSS bitmap installation, global invalidation, and terminal halt primitives.

The firmware reporting hooks in `include/hal/acpi.h` and `include/hal/device_tree.h` aggregate the descriptions consumed by interrupts, IOMMUs, clocks, caches, and serial discovery. Their exact boundary is documented in [HAL firmware consumers](../../firmware/consumers.md).

These interfaces are direct calls selected at build time. They do not allocate capability objects themselves. Kernel providers wrap only the serial and x86 I/O-port mechanisms. Cache maintenance is reached through core address-space and DMA operations. Terminal halt is internal kernel failure handling.
