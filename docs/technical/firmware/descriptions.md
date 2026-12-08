# Firmware descriptions

The firmware component validates bootloader-provided ACPI and flattened Device Tree data, then publishes immutable, allocation-free lookup interfaces to the kernel and HAL. Kernel capability providers build separate userspace views later in boot.

## Implementation map

- [Initialization and lifetimes](initialization-and-lifetimes.md) covers boot ordering, accepted physical ranges, publication, concurrency, and retained firmware pointers.
- [ACPI roots and tables](acpi.md) follows RSDP validation, XSDT and RSDT selection, table lookup, DSDT resolution, and malformed-table handling.
- [Device Tree validation and traversal](device-tree.md) describes FDT block validation, node identifiers, properties, phandles, and traversal costs.
- [Device discovery and address translation](device-discovery.md) covers compatible lookup, `reg`, `ranges`, PCI IOMMU maps, and discovery limits.
- [Capability views and uACPI](capabilities.md) distinguishes internal firmware pointers from filtered userspace protocols, exclusive ACPI claims, and userspace AML evaluation.
- [HAL consumers and architecture differences](consumers.md) maps tables and nodes to interrupt, timer, paging, cache, PCI, and IOMMU consumers on each architecture.
- [Failure, concurrency, and test boundaries](concurrency-and-tests.md) collects retry behavior, immutable-read assumptions, limits, and coverage.

## Layer boundary

`firmware/acpi/acpi.c` and `firmware/dt/dt.c` retain zero-copy views into boot memory. Once physical-memory management exists, `firmware/init.c` owns fixed physical backing claims for the pages containing those views. The parsers do not allocate device objects, evaluate AML, claim MMIO, or program hardware. HAL consumers decode the records they need. Kernel providers in `kernel/src/capability/` expose bounded copies, public node identifiers, and HAL-supplied controller identifiers. Some controller identifiers are physical MMIO register addresses. The providers do not return borrowed pointers into firmware storage.

Controller programming is documented in the [HAL interrupt](../hal/interrupts/index.md) and [HAL IOMMU](../hal/iommu/index.md) chapters. Bootloader pointer origin and memory-map normalization are documented in the [Limine handoff](../boot/limine.md).
