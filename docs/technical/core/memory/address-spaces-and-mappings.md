# Address spaces and mappings

`core/memory/address_space.c` implements a common mapping registry for CPU process spaces and DMA device spaces. `include/core/address_space.h` exposes address-space operations. `include/core/mapping.h` exposes stable mapping metadata.

## Address-space kinds and ownership

`struct address_space` contains an address interval, backend state, a spinlock, an AVL mapping root, an address-ordered list, a mapping count, and a destroying flag.

A process address space owns a `struct hal_paging_space`. Normal process spaces are embedded in `struct process` and are structurally owned rather than independently reference counted. `address_space_create_process()` creates the HAL space with a base of one minimum leaf and a size of `MM_USER_ADDRESS_SPACE_SIZE`.

The static kernel address space wraps `hal_paging_kernel_space()` and uses the configured kernel interval. Kernel and process projections share the same registry implementation. Their page flags differ by `HAL_PAGE_GLOBAL` versus `HAL_PAGE_USER`.

A device address space owns a controller index, context ID, `struct hal_iommu_space_state`, and atomic reference count. Its lifecycle and mapping behavior are described in [DMA and IOMMU mappings](dma-and-iommu.md).

## Mapping records

The private `struct mapping` in `core/memory/address_space_internal.h` stores:

- owner space, retained Memory, usable address, size, guards, memory type, and current access
- an atomic metadata reference count
- intrusive AVL links and address-order list links

Mapping creation starts with reference count two. One reference belongs to the active address-space registry. The second is returned to the caller. The Mapping retains its Memory for as long as it is active.

`mapping_release()` only releases metadata. It does not unmap an active Mapping. `address_space_unmap()` drops the registry reference and Memory reference. A caller-held descriptor reference can then keep address, size, guards, type, and last access readable after detachment. Its owner and Memory pointer are cleared before the registry reference is released.

Mapping records use PMM-backed slab pages. Empty slabs return their page to PMM.

## Placement and guards

`address_space_map()` always projects the complete exact Memory size. It first requires the Memory range to be aligned in backing coordinates to the target translation granule. Alignment defaults to that granule and must be a power of two no smaller than it. Guards must be granule multiples.

`mapping_place_locked()` handles two placement forms:

1. A nonzero requested address is checked for alignment, arithmetic overflow, address-space bounds, and overlap with the reserved intervals of adjacent mappings.
2. Address zero requests automatic placement. `find_placement()` scans the ordered list from the space base and selects the lowest gap in which the aligned usable range and both guards fit.

Guards reserve address space only. They have no Mapping object, backing storage, or hardware translation. Lookup uses only the usable interval, so a fault in a guard is unmapped.

After placement, the Mapping is inserted into both the AVL tree and linked list while `space->lock` is held. Randomized registry and placement tests are in `test/address_space/architecture.c`.

## Lazy process projections

For a process Mapping, `address_space_map()` validates the requested access and calls `hal_paging_mapping_supported()` for nonzero access. Execute additionally requires normal, CPU-accessible Memory. It then publishes only registry metadata. No anonymous page or CPU translation is created at map time.

Existing present extents must be compatible with the minimum paging granule. `physical_layout_compatible()` permits holes, but any partial present spans crossing the same logical granule must describe one consistent aligned physical unit.

`address_space_paging_flags()` maps Memory access exactly to HAL read, write, and execute bits plus user or global scope. There is no implicit read permission added to write or execute.

Access zero creates a reservation that cannot resolve faults. It can later be enabled with `address_space_protect()`.

## Protection changes

`address_space_protect()` holds `space->lock` and verifies that the Mapping is still owned by that space.

- Enabling execute rejects non-normal or non-CPU-accessible Memory and synchronizes every currently present backing span with `hal_cache_sync_executable_range_all_cpus()`.
- Changing one nonzero access mask to another walks the Mapping and protects each translation that is currently present.
- Changing nonzero access to zero walks and unmaps each present translation but preserves the Mapping and Memory.
- Changing zero to nonzero updates only Mapping access. Future faults install translations with the new mask.

Unmaterialized or otherwise absent leaves remain holes during either change. Direct HAL protect and unmap calls require complete mapped coverage, so the core performs this sparse walk explicitly. The access field is stored atomically after the HAL operations succeed. Fault handling still reads it while holding the address-space lock. The atomic accessor allows retained detached metadata to report its last value.

The platform paging backends implement map, unmap, protect, and remap with `struct paging_transaction` from `platforms/paging_transaction.c`. Transaction records restore page-table slots on failure and distinguish newly allocated tables, freed on abort, from retired tables, freed on commit. Each backend performs the required translation invalidation around commit or rollback.

## Unmap and destruction

`address_space_unmap()` removes hardware translations before registry state. If the HAL unmap fails, the Mapping remains active and retains its Memory. On success it removes the AVL and list links, clears ownership, releases Memory outside the lock, and drops the registry Mapping reference.

`address_space_destroy_process()` marks the space destroying and detaches every Mapping under the lock. For the kernel space it explicitly unmaps each active Mapping. For a nonkernel process it destroys the complete HAL paging space instead of issuing per-Mapping unmaps. It then releases every retained Memory and registry Mapping reference outside the lock.

The capability layer gives each published Mapping one unique `mapping_state` in `kernel/src/capability/memory.c`. That state retains the Mapping and identifies its owning process or device space. Explicit unmap and final-grant cleanup destroy the mapping capability object only after core unmap succeeds. A failed final-grant unmap leaves the zero-grant object registered so process cleanup can still identify and release a process-owned Mapping after userspace loses authority.

`kernel/src/capability/address_space.c` intersects address-space rights, Memory rights, and requested access before mapping. If Mapping capability publication or response copy fails, it unmaps and destroys the unpublished resource.

## Tests

- `test/address_space/architecture.c` covers registry invariants, placement, guards, lazy mappings, permissions, detached metadata, and process destruction.
- `kernel/test/selftests/address_space.c` exercises demand mapping and large-leaf splitting using the active architecture backend.
- `test/kernel_capability/memory.c` covers whole-Memory mapping, successful and failed last-authority cleanup, peer authority, and physical restrictions.
- Architecture paging implementations are in `platforms/pc_x86_64/hal/paging.c`, `pc_aarch64/hal/paging.c`, `pc_riscv64/hal/paging.c`, and `pc_loongarch64/hal/paging.c`.

Continue with [faults and address transfer](faults-and-transfers.md) and [concurrency, rollback, and limits](concurrency-and-cleanup.md).
