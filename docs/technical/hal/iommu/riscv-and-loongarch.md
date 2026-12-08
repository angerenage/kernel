# RISC-V and LoongArch IOMMUs

## RISC-V discovery

`platforms/pc_riscv64/hal/iommu/iommu.c` enumerates `riscv,iommu` Device Tree nodes and non-PCI IOMMU nodes from ACPI RIMT. Descriptors contain only kind and register address.

PCI requester routing combines `dt_pci_iommu_route()` with PCI root complex mappings from RIMT. The RIMT parser translates the requester range into a destination device ID and follows the destination node offset to a platform IOMMU. Malformed destinations, overlapping conflicting matches, and disagreement between Device Tree and ACPI report routing failure. A requester described by neither source can use direct DMA.

## RISC-V controller

`riscv_iommu_controller_init()` in `riscv.c` requires a nonzero interface version, 32 to 56 physical address bits, and at least one of Sv39x4, Sv48x4, or Sv57x4 capability bits. It selects the widest available mode and advertises a leaf at every level.

The backend allocates a device-directory root, a 256-entry command queue, and a 256-entry fault queue. It disables device translation and all queues, forces little-endian or native format control to zero, enables the command and fault queues, then tries three-level, two-level, and one-level device-directory modes in that order.

Device contexts are 32 or 64 bytes. The accepted directory depth determines source width, capped at 24 bits. PSCIDs are 20 bits. Map synchronization invalidates the complete PSCID and follows it with an I/O fence.

Write-only mappings are rejected. The PTE encoder sets accessed and dirty bits eagerly. It does not request hardware dirty tracking.

The clock path copies fault queue records into the common source, address, reason, and flags form before advancing the hardware head. The page-request queue remains disabled. The backend has no fault interrupt path, page-request handling, MSI translation, ATS, or process-directory support.

## LoongArch discovery

`platforms/pc_loongarch64/hal/iommu/iommu.c` accepts revision 1 ACPI IOVT controller structures that are not marked unusable. The descriptor supplies register size, address widths, page-table levels, leaf mask, segment, device ID, and maximum device count.

There is no Device Tree IOMMU discovery path. PCI requesters are accepted by segment and numeric limit only. Explicit source resolution and attachment enforce the same firmware maximum. The descriptor's controller device ID is not used in routing.

## LoongArch IOMMUv1

`loongarch_iommu_v1_controller_init()` in `v1.c` requires at least three firmware levels, a register window of at least `0x104` bytes, physical width of at least 14 bits, I/O width of at least 36 bits, and 16 KiB leaf support.

The implemented format has three levels, 11 index bits per level, and 16 KiB base pages. Physical width is capped at 48 bits and I/O width at 47 bits. Firmware can additionally enable 32 MiB leaves. Context IDs are four bits and source IDs are reported as 16 bits.

Initialization disables translation and performs a global `VBTC` operation. Translation is enabled on first attachment and remains enabled until controller deinitialization. Mapping synchronization performs two context-selected `VBTC` operations.

The controller exposes 16 attachment slots. This is a controller-wide limit even when many source IDs and translation spaces are otherwise valid.

## Current limits

RISC-V command and register waits are bounded, but every failure after live state publication is fatal. The implementation ignores address and hierarchy scope in IOTLB invalidation.

LoongArch does not implement queued invalidation or per-range invalidation. The published IOMMUv1 firmware interface describes a page-table exception interrupt but no fault-record queue or register format, so its polling hook has no records to expose.

The openEuler LoongArch IOMMU driver was also reviewed as an additional implementation reference. It defines exception-address registers but the corresponding driver implementation does not read them, register a fault handler, or define the missing source, reason, pending, and acknowledgement semantics.
