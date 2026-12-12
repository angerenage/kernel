# Memory objects and backing

`struct memory` presents an exact logical byte range. `struct memory_backing` owns the physical storage behind that range. Their public core interfaces are in `include/core/memory.h` and `include/core/memory_backing.h`.

## Memory views

The private `struct memory` in `core/memory/memory.c` contains a backing pointer, an optional immediate parent, an absolute backing offset, an exact view size, an atomic reference count, and an immutable `enum memory_type`.

`memory_create_anonymous()` rounds the requested capacity up to the PMM granule but preserves the exact requested Memory size. It creates a sparse `MEMORY_BACKING_ANONYMOUS` root with `MEMORY_TYPE_NORMAL`.

`memory_create_physical()` creates a fixed `MEMORY_BACKING_PHYSICAL` root for a granule-aligned range and preserves its contents. The requested memory type can be normal, device, or write-combining.

`memory_slice()` creates a distinct child view. The child points at the same backing, records `parent->backing_offset + offset`, copies the memory type, and retains its immediate parent. It does not retain the backing directly. This produces a parent chain whose root owns the backing reference.

A slice may begin or end at arbitrary byte offsets. `memory_range_is_backing_aligned()` checks the absolute backing offset and range size, so an unaligned slice remains readable and writable but cannot be mapped where the address-space granule requires backing alignment. `test/kernel_capability/memory.c` covers this distinction.

## Backing extent topology

`struct memory_backing` in `core/memory/memory_backing.c` contains:

- a spinlock protecting extent topology and `topology_generation`
- a red-black tree of `struct memory_backing_extent` keyed by logical offset
- size, kind, CPU accessibility, and atomic reference count
- fixed-physical claim metadata for external ownership tracking
- an optional retained `memory_charge` and the backing's page-rounded logical charge

An extent records a logical start, size, physical start, and source. PMM-sourced extents are returned to the PMM at final release. External extents are only removed from the external claim registry.

Holes are implicit. `memory_backing_query()` finds the extent containing an offset or the next extent and returns the largest present run or hole up to the requested maximum. Adjacent extents merge only when both logical and physical addresses are contiguous and their source is the same.

The red-black implementation is in `core/memory/memory_backing_tree.c`. Debug builds validate its ordering and balancing after a topology commit.

## Anonymous materialization

`memory_materialize()` translates a Memory-relative request to an absolute backing offset and delegates anonymous storage to `memory_backing_materialize()`. Offset and size must be PMM-granule aligned. Alignment defaults to the PMM granule and may be larger. Optional physical bounds are passed to `pmm_alloc()`. Fixed physical backing is already present, so materialization validates its physical range against the same alignment, minimum address, exclusive maximum address, and contiguity policy without allocating storage.

Materialization follows a plan and commit sequence:

1. Under `backing->lock`, the function snapshots `topology_generation` and derives holes that still need storage.
2. It drops the lock before PMM and metadata allocation.
3. `allocate_plan()` allocates physical extents, zeroes every new byte through the direct map, and links unpublished extent records into a pending list.
4. For noncontiguous requests, allocation may halve a failing hole request down to one PMM granule. For contiguous requests, each hole must occupy its exact expected physical interval.
5. The function reacquires the lock. If the topology generation changed, it returns all pending extents and retries against the new topology.
6. Otherwise `commit_pending_locked()` inserts and merges every extent, then increments the generation once.

Failure before commit returns all pending PMM extents and metadata. Already published extents are never removed. Concurrent materializers can allocate duplicate candidates temporarily, but only a generation-matched plan is published. `test/memory_backing/backing.c` verifies atomic allocation failure and concurrent publication of one extent.

## Quota accounting

Anonymous backing may carry one `memory_charge`, a core record independent of any capability implementation. The charge has a byte quota, aggregate logical and materialized counters, and an optional parent. Reserving logical capacity succeeds only if it fits at every level in that chain, a failed reservation rolls back levels already reserved. Derived MemoryAllocator capabilities create nested charges, so a child cannot exceed either its own configured quota or remaining capacity in an ancestor.

Logical capacity is reserved when the backing is created and is rounded to the PMM granule. Materialized usage is accounted only when the generation-matched plan publishes its extents under the backing lock. Pending extents do not consume materialized quota, failed and stale plans return only their temporary PMM pages and metadata. Final backing release returns each PMM extent's materialized usage, then its logical capacity, and drops the retained charge. This makes `allocated_bytes` the committed sparse capacity and `materialized_bytes` the portion represented by published PMM pages.

Allocator statistics cap logical headroom by the root's estimated physical headroom: PMM free bytes minus the root's unmaterialized commitments, saturating at zero. This constraint applies through the entire allocator hierarchy. Kernel and other uncharged physical allocations therefore reduce `available_bytes` without becoming part of the domain's `allocated_bytes` or `materialized_bytes`. The difference between quota, allocated and available capacity may be nonzero. The PMM total excludes boot-reserved ranges. The estimate is diagnostic only: it neither reserves physical pages nor changes logical allocation admission, and concurrent samples or pending extents can temporarily affect it. Fixed physical claims remain outside anonymous-memory quota accounting.

## Fixed physical ownership

`memory_backing_create_physical()` first calls `pmm_claim()` for the exact range.

- Managed free memory becomes a `MEMORY_BACKING_EXTENT_PMM` claim. It is CPU accessible and is returned by `pmm_free()` when the backing dies.
- A range completely outside PMM management becomes `MEMORY_BACKING_EXTENT_EXTERNAL`. A global red-black claim registry rejects overlap with other external physical backings. Final release removes the registry entry but does not free physical memory.
- A managed collision or partial intersection fails without creating a backing.

`external_cpu_accessible` is used only for unmanaged physical ranges. Kernel memory allocator claims pass false, so ordinary byte transfers to external MMIO-like ranges are disabled. Managed physical claims are considered direct-map accessible regardless of that field.

The implementation therefore claims fixed physical memory exclusively. It does not merely create an unowned view.

## Reads, writes, and transfer eligibility

`memory_read()` and `memory_write()` require `memory_can_transfer()`. The Memory must have `MEMORY_TYPE_NORMAL` and its backing must be CPU accessible.

Reads copy present runs through the direct map and synthesize zero bytes for holes. They do not materialize storage. Writes round the touched interval outward to PMM granules, materialize it for anonymous backing, then copy into every present span. Fixed physical writes require the range already to be present.

Zero-size transfers validate only the view-relative offset. They accept a null data pointer.

## Reference and metadata lifetime

Memory and backing reference counts use atomic compare-and-exchange retain and fetch-sub release. Retain fails after the count reaches zero or at overflow. Final `memory_release()` frees the Memory control slot and iteratively releases its parent chain. A root final release calls `memory_backing_release()`.

Final backing release removes an external claim when present, recursively releases every extent, returns any anonymous-backing charge, and frees the backing record. The caller must already prevent concurrent queries or materialization. The reference count protects lifetime, while `backing->lock` protects topology. It does not make use of an unretained pointer safe.

Memory, backing, and extent metadata use PMM-backed slab pages. Completely empty slabs are returned to PMM. The slab locks are distinct from backing topology locks so a materialization plan can allocate metadata without holding `backing->lock`.

## Tests

- `test/memory/memory.c` covers exact anonymous size, sparse zeroes, shared slice contents, absolute offsets, fixed physical placement constraints, transfer restrictions, and deep iterative release. The PMM kernel selftests also exercise fixed physical constraints against managed memory.
- `test/memory_backing/backing.c` covers sparse writes, placement, coalescing, claim ownership, external overlap, rollback, and concurrent materialization.
- `test/memory_backing/tree.c` covers randomized tree operations and balancing.
- `test/kernel_capability/memory.c` covers allocator policy, slices, physical claims, and capability-facing lifetimes.

Continue with [address spaces and mappings](address-spaces-and-mappings.md) and [faults and address transfer](faults-and-transfers.md).
