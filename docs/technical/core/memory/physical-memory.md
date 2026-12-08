# Physical memory management

The physical memory manager in `core/memory/pmm.c` owns page-granular allocation state for boot ranges marked usable. Its interface is declared in `include/core/pmm.h`.

## Initialization and range normalization

`kernel_init_memory()` in `kernel/src/init.c` converts every boot `struct mem_range` into `struct pmm_memory_range`. Only `MEM_RANGE_USABLE` becomes usable. Reserved, ACPI, bad, bootloader-reclaimable, kernel, module, framebuffer, and other ranges remain outside the allocator.

`pmm_init()` performs these steps:

1. `pmm_memory_map_valid()` rejects a null or empty map, address overflow, and overlap between any nonempty entries. Reserved entries therefore also constrain usable entries.
2. `pmm_usable_extent()` rounds each usable start upward and end downward to the 4096-byte `PMM_ALLOCATION_GRANULE`.
3. `pmm_next_range()` orders the normalized extents by physical address and merges physically adjacent usable entries.
4. `pmm_measure_ranges()` computes the descriptor count, managed byte total, and bitmap storage with overflow checks.
5. `pmm_find_metadata_extent()` selects the lowest normalized range large enough for all descriptors and both bitmaps.
6. The metadata is written through `direct_map_offset`, zeroed, and marked allocated and reserved in its containing range.

Each private `struct pmm_range` stores the normalized address and size, granule counts, a cached first-free index, and two bitmaps. `allocated` records live allocations or claims. `reserved` currently marks only PMM metadata and prevents it from being freed.

The metadata consumes ordinary managed memory. `pmm_total_size()` includes those bytes while `pmm_free_size()` excludes them. `test/pmm/free.c` verifies that metadata granules remain reserved.

## Allocation policy

`pmm_alloc()` accepts `struct pmm_alloc_request` with a byte size, alignment, inclusive minimum address, and exclusive maximum address. Size must be a nonzero granule multiple. Alignment zero selects the granule. Other alignments must be powers of two no smaller than the granule.

The allocator scans normalized ranges in physical-address order. `pmm_find_free_extent()` begins at the greater of the requested minimum, range start, and cached first-free address. It aligns the candidate and scans the allocation bitmap for a complete free run. On collision it advances beyond the first occupied granule and realigns.

This is a lowest-range, lowest-suitable-address policy. It does not rank ranges, preserve large runs, compact memory, or migrate allocations. A request succeeds only when one physically contiguous run satisfies all constraints.

Publication is atomic under `pmm_lock`. On success the function sets every allocation bit, updates range and global free counts, advances `first_free_granule` when needed, and then returns the extent. Validation and search failures leave accounting unchanged. `test/pmm/allocation.c` covers constrained placement, malformed requests, and atomic failure.

## Exact physical claims

`pmm_claim()` reserves an exact, aligned extent without choosing its address. It returns:

- `PMM_CLAIM_OK` when the extent is fully inside one managed range and every granule was free
- `PMM_CLAIM_NOT_MANAGED` when it does not intersect managed memory
- `PMM_CLAIM_UNAVAILABLE` for malformed input, overlap with an allocation, or an extent that intersects but is not fully contained in one managed range

The distinction lets fixed physical backing use PMM ownership for managed RAM and a separate external-claim registry for unmanaged physical addresses. A claim never crosses a normalized PMM range boundary.

`pmm_free()` requires one fully contained extent whose granules are all allocated and none are reserved. It validates the complete run before clearing any bit, so failed frees preserve state. A successful free updates `first_free_granule` and byte accounting.

The PMM does not record allocation identities. Any kernel caller with the exact address and size can free a nonreserved allocated run. Ownership is therefore a convention enforced by the layers that hold `struct pmm_extent`, not by PMM handles.

## Synchronization and lifetime

`pmm_lock` is an interrupt-saving spinlock with `SPINLOCK_ORDER_PMM`. Initialization, allocation, claim, free, and statistic reads all use it. The lock protects bitmap contents, range counters, global counters, and initialization state.

The metadata address is retained only through the direct-map pointer in `pmm_ranges`. It is never relocated or released. The direct map must remain valid for the kernel lifetime.

`pmm_init()` clears the global PMM state before validating a new map. Production calls it once during boot. Calling it again while allocations are live is unsupported and would discard allocator ownership information. Native tests reinitialize isolated arenas only after abandoning their prior state.

## Tests

- `test/pmm/memory_map.c` covers overlap rejection, unordered adjacency, boundary trimming, and physical address zero.
- `test/pmm/allocation.c` covers exhaustion, reuse, address windows, alignment, exact claims, accounting, and malformed inputs.
- `test/pmm/free.c` covers reserved metadata and all-or-nothing free validation.
- `test/pmm/concurrency.c` performs concurrent allocation and free round trips.
- `test/pmm/contiguous.c` exercises contiguous extent allocation.

Continue with [memory objects and backing](objects-and-backing.md).
