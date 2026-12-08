# Attachment and isolation

## Core bind flow

`dma_bind()` in `core/dma.c` attaches one source to one compatible device AddressSpace:

1. Decode the controller index and local source ID.
2. Require the AddressSpace to belong to the same controller.
3. Allocate `struct dma_binding` and retain the AddressSpace outside the controller lock.
4. Under `dma_controller.lock`, reject an existing active binding for the source.
5. Call `hal_iommu_attach()` for a translated controller.
6. Publish the active binding with one caller reference and one registry reference.

VT-d, AMD, SMMUv3, and RISC-V also reject an already valid native source entry. LoongArch instead selects the first free attachment slot without independently checking whether another slot has the same source ID. The core binding registry provides duplicate-source exclusion for callers using `dma_bind()`.

`dma_unbind()` calls `hal_iommu_detach()` before removing the binding from the registry. A detach failure preserves the active binding and AddressSpace reference. Successful detach leaves the hardware source blocked, clears attachment state, then lets core release the relationship.

## VT-d and AMD source contexts

VT-d treats the 16-bit source ID as bus and device-function. Attach lazily allocates a 4 KiB context table for the bus, writes the domain ID, adjusted guest width, and translation root, then performs global context and IOTLB invalidation. Detach clears the context entry and reclaims an empty per-bus table after invalidation.

AMD indexes a dense device table directly by the 16-bit source ID. Attach writes the translation root, four-level mode, domain ID, and read-write permission on the device-table entry. Detach clears the entry. Both operations invalidate that device and wait for command completion.

## SMMUv3 stream entries

SMMUv3 indexes a stream table by source ID. A linear table is used for small SID widths. A two-level table with eight low SID bits is allocated lazily for larger widths.

Attach writes a stage 2 STE containing the VMID, fixed VTCR parameters, and root address. It publishes the valid word last and invalidates the stream entry. Detach clears valid first, invalidates, clears the remaining words, decrements `stream_count`, and reclaims an empty second-level stream table after a global configuration invalidation.

GBPA is programmed to abort unmatched streams during controller initialization. The implementation does not install bypass entries.

## RISC-V device contexts

RISC-V selects a one-level, two-level, or three-level device directory accepted by hardware. Source bits are split between 32-byte or 64-byte device-context tables. Missing directory levels are allocated during attach.

Attach writes PSCID and `iosatp`, publishes the valid bit last, invalidates a changed directory hierarchy when needed, invalidates the device ID, and waits for an I/O fence. Detach clears valid first, invalidates the device and PSCID, clears the context, and reclaims empty directory tables only after a directory invalidation.

## LoongArch attachment slots

LoongArch has 16 software-tracked hardware slots. Attach chooses the first free slot, programs directory geometry and root registers for the space's four-bit context, writes an `EIVDB` source-to-context entry, enables translation globally, and synchronizes that context.

Detach clears the selected slot through `EIVDB`, synchronizes the old context, and frees the slot. Global translation remains enabled until controller deinitialization.

## Isolation boundary

Attachment activates translation for future requests from the source. The HAL does not stop a device before changing its source entry. Driver or bus code must quiesce DMA when changing mappings or detaching if the device can issue concurrent requests.

No backend implements PASID, substream IDs, nested translation, shared virtual addressing, ATS invalidation, PRI, or page-request handling. One source can target only one core device AddressSpace at a time.
