# Concurrency, rollback, and limits

Memory operations combine atomic lifetime counters, ordered spinlocks, and local transactions. No single transaction spans PMM allocation, backing publication, page-table installation, capability publication, and userspace response copy.

## Lock ownership

The main locks and protected state are:

- `pmm_lock` protects PMM ranges, bitmaps, first-free hints, and byte accounting.
- `memory_allocator_lock` protects Memory control slabs.
- `metadata_lock` protects backing and extent metadata slabs.
- `external_claim_lock` protects exclusive unmanaged physical claims.
- `memory_backing.lock` protects one backing's extent tree and topology generation.
- `mapping_allocator_lock` protects Mapping control slabs.
- `address_space.lock` protects Mapping ownership, AVL and list links, placement, current hardware operations, and destruction.
- `dma_controller.lock` protects context free IDs, active Bindings, and controller attachment operations.

The lock classes in `include/core/spinlock.h` define the intended order. Address-space fault and mapping paths can hold `SPINLOCK_ORDER_VADDR` while entering backing and PMM operations. Backing allocation deliberately drops its topology lock before allocating PMM pages or metadata.

Address transfer holds one address-space lock throughout validation and backing copies. Cross-space copies order the two locks by address. DMA cache sync retains the Memory under the device-space lock, then releases that lock before iterating backing spans.

## Reference invariants

Memory, backing, quota-charge, Mapping, device-space, and Binding counters use atomic retain-unless-zero and final fetch-sub release.

- A Memory slice retains its immediate parent. Only a root releases the backing.
- A child quota charge retains its parent, and a charged anonymous backing retains its charge. A charge's final release requires both usage counters to be zero.
- An active Mapping owns one Mapping reference and one Memory reference.
- A Mapping caller or mapping capability may retain descriptor metadata after unmap, but detached metadata no longer owns Memory.
- A process owns its embedded address space structurally. Code that needs it across process teardown retains the process.
- A device space is independently reference counted. Mapping capability state and active DMA Bindings retain it.
- An active DMA Binding has a controller-registry reference and retains its device space.

Final-release underflow and several impossible cleanup failures call `hcf()`. These paths treat invariant violation or failure to release known-owned physical state as unrecoverable.

Atomic reference counts do not replace acquisition discipline. A raw pointer cannot safely race its final release. Registry locks, a retained parent, a process reference, a capability object reference, or another structural owner must keep the object reachable while retain is attempted.

## Transaction boundaries

The layers provide the following rollback behavior:

- PMM allocation, claim, and free validate before bitmap mutation. Failure leaves PMM accounting unchanged.
- Anonymous materialization allocates unpublished pending extents. A stale topology generation or allocation failure returns all pending pages. Published extents remain.
- Logical quota reservations span a charge and its ancestors. If a later level rejects a reservation, earlier levels are returned before the allocation fails. Materialized accounting occurs only at successful backing publication, within already reserved logical capacity.
- CPU and IOMMU page-table operations use `paging_transaction` to restore modified slots and free the correct new or retired table pages.
- Device projection removes an already mapped IOMMU prefix if a later physical run fails.
- Core Mapping placement failure discards the unpublished Mapping and its Memory retain.
- Capability handlers unmap newly created Mappings or destroy newly published capabilities when later publication or response copy fails.

The boundaries do not compose into global rollback. In particular:

- A failed CPU PTE install keeps backing materialized.
- A failed prefault may keep both backing and translations for an earlier prefix. The detailed prefault API reports this as partial completion.
- A failed device Mapping may keep backing materialized after IOMMU rollback.
- A failed backing write may leave an earlier copied prefix. Address transfer reports this as partial completion.
- A failed cache synchronization may have completed earlier span operations.

These partial effects remain valid owned state and are cleaned up by the normal Memory or address-space lifetime.

## Teardown races

`address_space.destroying` is set while holding the space lock before detaching mappings. Operations check initialization before locking and again where publication races matter. Mapping ownership is always rechecked under the lock before protect, unmap, fault, prefault, or DMA sync proceeds.

Process destruction clears Mapping owners and destroys the process page-table hierarchy. Retained Mapping descriptors survive without access to their former Memory. Capability `mapping_state` resolves a process owner through `process_acquire()` and verifies `address_space_contains_mapping()` before each operation, so stale capability calls fail after process teardown.

Final device-space destruction unmaps every nonzero-access IOMMU Mapping while holding its lock. A failure is treated as fatal because the code cannot safely release the IOMMU hierarchy or backing while translations might remain active. It then detaches descriptors, deinitializes the empty IOMMU space, and returns the context ID.

Unmapping an individual Mapping is fail-closed. HAL failure leaves the registry and Memory reference intact. Explicit capability unmap and zero-grant cleanup preserve the capability object until core unmap succeeds, retaining the ownership record needed by later process cleanup.

Backing final release assumes no concurrent topology operation remains. Address-space and Mapping ownership supply that exclusion for normal paths. Direct callers of the Memory API must retain the Memory across every query, read, write, or materialize operation.

## Resource limits

The subsystem has these practical limits:

- PMM allocations are physically contiguous within one normalized range. There is no compaction or reclaim.
- Anonymous Memory capacity is rounded to one PMM granule, while its exposed size remains exact.
- Mapping size is always the complete Memory size. Partial projection requires a Memory slice, which must still meet backing alignment.
- Mapping metadata is constant-size per Mapping. Backing extent metadata grows with materialized fragmentation.
- Page-table transaction logs use inline records and can allocate additional PMM pages. Failure to grow the log aborts the hardware operation.
- Process and device virtual placement is limited by reported address widths and the sentinel use of address zero.
- DMA context IDs and source IDs are limited by controller-reported bit widths.
- Normal anonymous Memory is limited by the quota of its allocator capability and every ancestor. The reported allocation and materialization counters are page-rounded aggregate values for that allocator subtree. Available capacity also reflects estimated root physical headroom, including the pressure from uncharged PMM consumers. These statistics are approximate, not a synchronized snapshot or an admission guarantee. Fixed physical claims and kernel metadata remain outside anonymous-memory quota accounting.

Materialization retries whenever another thread changes backing topology before commit. The loop has no retry bound or fairness mechanism. Under continuous conflicting materialization it can starve while remaining memory-safe.

The focused pages explain the responsible functions and tests. Start at [physical memory management](physical-memory.md), [memory objects and backing](objects-and-backing.md), [address spaces and mappings](address-spaces-and-mappings.md), or [DMA and IOMMU mappings](dma-and-iommu.md).
