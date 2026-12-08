# HAL consumers and architecture differences

HAL firmware consumers validate table-specific records and report the descriptions they reserve from generic userspace access. The common firmware layer only validates outer ACPI tables and the structural Device Tree.

## Consumption reports

`hal_acpi_consumed_tables()` returns signatures that the platform HAL interprets internally. The ACPI capability provider hides every instance of those signatures.

`hal_device_tree_consumed_nodes()` returns individual nodes as unsupported, interrupt controllers, or DMA controllers. The Device Tree provider hides each reported node and its subtree. Typed reports allow the provider to call the architecture's `hal_device_tree_interrupt_translate()` or `hal_device_tree_dma_translate()` function for phandle specifiers.

These reports describe the capability boundary. They do not transfer or extend the lifetime of firmware storage, which remains owned by the boot firmware layer.

## Architecture map

| Architecture | ACPI consumed by the HAL | Device Tree consumed by the HAL |
| --- | --- | --- |
| x86_64 | MADT through `APIC`, DMAR, IVRS, and a selected SPCR | No platform HAL consumption report |
| AArch64 | MADT through `APIC`, IORT, and selected GTDT and SPCR tables | GICv2, GICv3, unsupported GIC V2M nodes, SMMUv3 DMA controllers, the architected timer, and the selected PL011 console |
| RISC-V | RIMT and selected RHCT and SPCR tables | PLIC, APLIC, hidden IMSIC nodes, IOMMU DMA controllers, CPU description subtrees, and the selected NS16550 console |
| LoongArch | MADT through `APIC`, IOVT, and a selected SPCR | Interrupt-controller nodes, including explicitly unsupported controller forms, and the selected NS16550 console |

`GTDT`, `RHCT`, and `SPCR` are reported as consumed only when timer or console discovery selects their ACPI descriptions. Selected Device Tree timer and console nodes are also reported by platform consumers.

The exact controller parsing and programming paths are documented in [HAL interrupts](../hal/interrupts/index.md) and [HAL IOMMU](../hal/iommu/index.md).

## Other firmware reads

Some platform code reads firmware directly. Not every read produces a generic consumption report.

- RISC-V clock initialization reads `timebase-frequency` from a `cpus` root child or the ACPI RHCT time-base field. A matching `cpus` node and its subtree are hidden from the public tree.
- RISC-V paging scans enabled CPU ISA descriptions for `svpbmt`.
- RISC-V cache initialization scans `zicbom` and requires one consistent power-of-two block size. Enabled CPU nodes are also reported individually so nonstandard layouts remain hidden.
- x86_64 clock frequency currently comes from the Limine handoff rather than ACPI.

Serial discovery is also architecture-specific. AArch64 selects PL011 through Device Tree or SPCR. RISC-V and LoongArch accept NS16550-compatible devices through the same sources, but require byte-wide, unshifted registers for Device Tree selection. x86_64 accepts a supported SPCR system-I/O UART and otherwise falls back to legacy COM1 at I/O port `0x3f8`, including when an SPCR is present but unusable.

The consumption policy hides a node and its complete subtree whenever platform HAL discovery reads that description for kernel configuration. Diagnostic traversal does not claim descriptions, and userspace-oriented host discovery remains visible.

## Timers, PCI, and devices

Architecture interrupt and IOMMU discovery decodes MADT-family tables, IORT, RIMT, IOVT, DMAR, IVRS, or compatible Device Tree nodes. Table decoders validate their own variable records. Some return controllers parsed before a malformed later record, so a valid outer table does not imply an all-or-nothing controller set.

Userspace firmware services discover general PCI roots from ACPI MCFG or Device Tree host nodes. AML evaluation discovers namespace devices and resources. The kernel does not merge these inputs into one firmware device graph.

Timer discovery is architecture-specific. The present common firmware APIs do not define a portable timer-description object. CPU topology primarily comes from the bootloader response, with firmware tables used by individual HAL backends where their implementations require it.

See [Initialization and retained storage](initialization-and-lifetimes.md) for when these consumers run and [Capability views](capabilities.md) for what remains visible afterward.
