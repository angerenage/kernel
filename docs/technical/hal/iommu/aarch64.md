# Arm SMMUv3

## Discovery and source IDs

`platforms/pc_aarch64/hal/iommu/iommu.c` enumerates SMMUv3 register frames from `arm,smmu-v3` Device Tree nodes and ACPI IORT SMMUv3 nodes. `iort.c` finds the unique PCI root complex for a segment and follows its ID mappings until an SMMUv3 node supplies the controller address and StreamID.

When Device Tree and IORT both route a requester, both controller address and StreamID must agree for `hal_iommu_pci_source()` to report a match. A route supplied by only one source is accepted. A mismatch reports a routing failure to `dma_pci_source_resolve()`. A route that names no discovered controller is also rejected. Direct DMA is selected only when neither firmware source supplies a route.

## Controller requirements

`aarch64_smmuv3_controller_init()` in `smmuv3.c` requires stage 2 translation, the AArch64 translation-table format, coherent table walks, 4 KiB granules, supported table endianness, and no firmware-preset stream table or queue. Output address size is capped at 48 bits. StreamID width is capped at 24 bits.

The translation format is fixed to four-level, 48-bit stage 2 with 4 KiB, 2 MiB, and 1 GiB leaves. VMID width is 8 or 16 bits from IDR0.

The command and event queues are each capped at 256 entries. Small StreamID widths use a linear stream table. Larger widths use a two-level table with eight low StreamID bits. Controller memory is allocated through the PMM and must fit the output address mask.

Initialization disables the SMMU, programs cacheability and shareability controls, installs stream, command, and event tables, programs GBPA to abort unmatched streams, then enables both queues and the SMMU. It globally invalidates stream configuration before returning. The clock path drains event records through the common fault contract and treats a queue overflow as loss of the isolation diagnostic.

## Translation and attachment

The backend uses stage 2 descriptors from `platforms/iommu_page_table.c`. Every map, protect, or unmap synchronizes with VMID-scoped `TLBI_S12_VMALL` followed by `CMD_SYNC`. Range-selective invalidation is not implemented.

Attach publishes a stage 2 STE with fixed VTCR fields, VMID, and root address. Valid is written last. Detach clears valid first. Each transition uses `CFGI_STE` and command completion. Empty second-level stream tables are removed only after `CFGI_ALL` completion.

The shared engine applies break-before-make to stage 2 descriptor replacement and rollback.

## Current limits

The backend does not implement stage 1, nested translation, substreams, ATS, PRI, or an ITS relationship.
