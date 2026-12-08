# Mapping and invalidation

## Map flow

`hal_iommu_map()` delegates to `iommu_pt_map()` with a controller-specific `iommu_pt_sync_fn`:

1. Validate nonzero access, alignment, range overflow, I/O width, physical width, and complete absence of existing leaves.
2. Select the largest supported leaf for each aligned extent.
3. Allocate missing intermediate tables and record every changed slot in `struct paging_transaction`.
4. Write leaf entries with native address and permission bits.
5. Clean the live hierarchy from child tables to their parents through `hal_cache_sync_for_device()`.
6. Publish table writes with a release fence, or `dsb oshst` on AArch64.
7. Synchronize the controller for the context.
8. Commit table ownership and add the request size to `mapped_size`.

An overlap fails before mutation. An allocation or transaction-record failure rolls back every changed slot, synchronizes the restored hierarchy, and frees newly allocated tables.

## Protect and unmap

Protect and unmap first use `iommu_pt_range_mapped()` to require complete coverage. A hole causes failure before mutation.

Partial operations on a large leaf call `iommu_pt_split_leaf()`. The replacement child table contains equivalent smaller leaves. Protect rewrites permissions over the selected range. Unmap clears leaves and retires any lower table that becomes empty. Retired tables are freed only after successful invalidation.

Arm stage 2 uses break-before-make when replacing a valid descriptor. The engine clears the old slot, publishes, synchronizes, installs the new descriptor, publishes again, and synchronizes again where required. Rollback applies the same rule when restoring an Arm descriptor.

`mapped_size` changes only after a successful map or unmap. Protection leaves it unchanged. The count is a byte total, not a queryable mapping registry.

## Native entry formats

`platforms/iommu_page_table.c` encodes five formats:

- VT-d uses read and write bits as presence and bit 7 for a superpage.
- AMD uses valid and translation bits, read and write bits 61 and 62, and a level field for hierarchy entries.
- Arm uses stage 2 block or page descriptors, S2AP permissions, inner-shareable normal memory attributes, access flag, and execute-never bits.
- RISC-V uses valid, read, write, accessed, and dirty bits with PPN encoding. Write-only is rejected because a writable RISC-V PTE without read is not emitted.
- LoongArch uses valid, huge-leaf, read, and write bits with a 16 KiB base page.

The implementation does not expose device memory types, coherency attributes, execute permission, dirty tracking, or translation queries through the IOMMU HAL.

Table publication synchronizes every live table for device access before the ordering barrier and controller invalidation. Cleaning children before parents prevents a newly visible parent entry from leading a noncoherent walker to stale child contents. Coherent platforms implement the cache operation as the ordering required by their architecture. A cache synchronization failure during empty-space creation rejects the space. A later failure is fatal because hardware may have observed only part of a hierarchy update.

## Invalidation implementations

VT-d performs a global context-cache invalidation when hierarchy changed, then a global IOTLB invalidation. It requests read or write draining when the capability register reports support. It does not use context-selective or page-selective invalidation.

AMD queues a domain page invalidation for the context and follows it with a completion-wait command. The request covers the full domain. The hierarchy-change flag changes the command's page-size bit.

SMMUv3 queues `TLBI_S12_VMALL` for the VMID and then `CMD_SYNC`. It ignores the supplied range and hierarchy flag.

RISC-V queues a PSCID-scoped `IOTINVAL` and an `IOFENCE` with prior-read and prior-write completion. It ignores the supplied range and hierarchy flag.

LoongArch selects the four-bit context in `EIVDB`, issues two `VBTC` operations, and waits after each. It ignores the supplied range and hierarchy flag.

## Failure contract

Validation, conflict, and allocation failures return `false` with the software hierarchy restored. A controller synchronization failure does not return a partially updated space. The shared engine calls `hcf()` if its sync callback fails after publication or during rollback.

The invalidation callbacks use bounded polling. VT-d, AMD, SMMUv3, RISC-V, and LoongArch all use a limit of one million attempts. Exhaustion becomes fatal once live translation state depends on completion.
