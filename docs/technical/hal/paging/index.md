# HAL paging implementation

The paging HAL translates the architecture-neutral requests in `include/hal/paging.h` into CPU page-table updates. It owns translation tables and architecture paging-space records. Core address spaces own virtual placement, mappings, backing memory, and fault policy. See [address spaces and mappings](../../core/memory/address-spaces-and-mappings.md) and [faults and address transfer](../../core/memory/faults-and-transfers.md) for those layers.

## Implementation map

- [Formats, permissions, and memory types](formats-and-permissions.md) describes translation levels, leaf sizes, descriptor encodings, protection checks, and cache attributes.
- [Paging spaces and activation](spaces-and-activation.md) follows global initialization, process root creation, activation, and destruction.
- [Mapping operations](mapping-operations.md) explains map, query, remap, protect, unmap, large-leaf splitting, and range validation.
- [Transactions and rollback](transactions-and-rollback.md) describes the shared change log, table allocation and retirement, commit, abort, and allocation failures.
- [TLB synchronization](tlb-synchronization.md) compares local invalidation and cross-CPU completion on all four architectures.
- [Architecture differences and test boundaries](architecture-differences.md) collects verified differences, implementation limits, and coverage.

## Shared contract

`struct hal_paging_info` reports the minimum accepted granularity and a bit mask of leaf sizes. Bit N represents a `2^N` byte leaf. Every current backend uses a 4 KiB minimum.

`hal_paging_map()` installs a contiguous virtual to physical projection with explicit flags and a `memory_type`. `hal_paging_remap()` changes only physical targets. `hal_paging_protect()` changes only flags. `hal_paging_unmap()` removes translations and `hal_paging_query()` returns the containing leaf, including its offset-adjusted physical address.

The interface returns `false` for invalid geometry, unsupported attributes, allocation failure, conflicts, or missing translations where the operation requires them. Hardware synchronization failures are not returned. The backends call `hcf()` or wait indefinitely in those paths.

## Serialization and ownership

Each backend has one IRQ-saving `paging_lock` with lock order `SPINLOCK_ORDER_PAGING`. It serializes initialization, queries, paging-space changes, activation bookkeeping, and page-table mutation. Page-table pages and paging-space storage come from the PMM and are accessed through the direct map.

The page tables do not own mapped data pages. Core Memory objects retain backing storage while mappings exist. The HAL owns only its roots, lower translation hierarchy, paging-space record, and temporary transaction log. [Memory object lifetime](../../core/memory/objects-and-backing.md) therefore remains separate from page-table lifetime.
