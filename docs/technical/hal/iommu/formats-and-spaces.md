# Translation formats and spaces

## Reported geometry

Successful controller initialization returns `struct hal_iommu_info`. Core validates the kind, minimum power-of-two leaf, leaf mask, I/O width, physical width, context width, and source width before publishing the controller as initialized.

Current formats are:

| Backend | Levels | Minimum leaf | Larger leaves | I/O width | Context width |
| --- | ---: | ---: | --- | --- | --- |
| Intel VT-d | Selected from SAGAW | 4 KiB | 2 MiB and 1 GiB when advertised | Limited by MGAW and selected AGAW | 4 to 16 bits |
| AMD IOMMU v1 | 4, within the HATS limit | 4 KiB | 2 MiB and 1 GiB from the base host format | At most 48 bits | 16 bits |
| Arm SMMUv3 stage 2 | 4 | 4 KiB | 2 MiB and 1 GiB | 48 bits | 8 or 16 bits |
| RISC-V IOMMU | Sv39, Sv48, or Sv57 | 4 KiB | Every implemented higher translation level | 39, 48, or 57 bits | 20 bits |
| LoongArch IOMMUv1 | 3 with 11-bit indexes | 16 KiB | 32 MiB when firmware advertises it | 36 to 47 bits | 4 bits |

Bit N in `leaf_size_mask` represents a `2^N` byte leaf. The common engine chooses the largest supported leaf compatible with I/O address, physical address, and remaining size.

All formats support read, write, and read-write mappings except RISC-V, where `iommu_pt_access_supported()` rejects write-only leaves. Execute permission is not part of `enum hal_iommu_access`.

## Shared hierarchy state

`struct hal_iommu_space_state` contains `struct hal_iommu_page_table_state`. The latter records the root physical address, PMM allocation size, mapped byte count, controller identity, context ID, and translation level count.

`iommu_pt_space_init()` allocates and zeroes one root through the PMM. The allocation is at least the PMM granule and at least the native IOMMU table size. It rejects a root outside the controller's physical address mask. The empty root is synchronized for device access before the space becomes usable, which also verifies that the platform can publish page tables for hardware walks.

Lower tables are allocated lazily by `iommu_pt_walk()`. They use the same allocation size as the root and are accessed through the kernel direct map. Mapped data pages are never owned by the hierarchy.

`iommu_pt_space_deinit()` only acts when `mapped_size` is zero. It recursively frees lower tables and the root, then clears the state. The function returns no status. Core must remove every active mapping before final device-space release.

## Context identifiers

`dma_address_space_create()` acquires a nonzero context ID from the selected core controller. IDs increase monotonically, then return through a free-ID stack. Capacity for returning an ID is reserved before the ID is issued, so `dma_controller_release_context()` does not allocate.

The maximum core ID is `2^context_id_bits - 1`. Context zero remains unused by translated device spaces. LoongArch therefore exposes 15 core translation spaces even though its hardware has 16 directory contexts.

Space creation then allocates one PMM granule for `struct address_space`, initializes `struct hal_iommu_space_state`, and sets the usable I/O interval from one minimum leaf to the controller's address limit. I/O address zero remains the automatic-placement sentinel.

## Controller-owned memory

Controller initialization separately allocates source tables and command queues:

- VT-d allocates a 256-entry root table and allocates per-bus context tables on attachment.
- AMD allocates a dense 65536-entry device table and an 8 KiB command buffer.
- SMMUv3 allocates a linear or two-level stream table and a bounded command queue.
- RISC-V allocates a device-directory root and a 256-entry command queue, then allocates lower device-directory tables on attachment.
- LoongArch uses controller registers for 16 attachment slots and allocates no controller source table or command queue.

Controller deinitialization is not used by the persistent core controller registry. Hardware selftests call it directly. Each backend refuses or returns early while source entries remain attached.
