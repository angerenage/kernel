# Memory subsystem implementation

The memory subsystem separates ownership of physical extents, logical byte storage, CPU and device projections, and safe access to process memory. The layers share the PMM allocation granule, but they have different lifetime and rollback rules.

## Implementation map

- [Physical memory management](physical-memory.md) describes boot range ingestion, bitmap ownership, allocation, exact claims, and PMM accounting.
- [Memory objects and backing](objects-and-backing.md) describes sparse storage, fixed physical claims, slices, extent publication, and reference lifetimes.
- [Address spaces and mappings](address-spaces-and-mappings.md) describes placement, guards, mapping descriptors, CPU page tables, permissions, and teardown.
- [Faults and address transfer](faults-and-transfers.md) follows demand materialization, page-fault dispatch, prefaulting, and kernel access to userspace buffers.
- [DMA and IOMMU mappings](dma-and-iommu.md) describes device address spaces, eager IOMMU projection, direct DMA, bindings, and cache synchronization.
- [Concurrency, rollback, and limits](concurrency-and-cleanup.md) collects lock ownership, reference invariants, transactional boundaries, cleanup, and implementation limits.

## Layering

The principal records are:

- `struct pmm_range` in `core/memory/pmm.c`, which owns allocation and reservation bitmaps for one normalized physical range
- `struct memory_charge` in `core/memory/memory_charge.c`, which owns a quota, aggregate usage counters, and an optional parent charge
- `struct memory_backing` in `core/memory/memory_backing.c`, which owns sparse or fixed physical extents
- `struct memory` in `core/memory/memory.c`, which presents an exact-sized root or slice view
- `struct address_space` in `include/core/address_space.h`, which owns a mapping registry and either a CPU paging space or an IOMMU space
- `struct mapping` in `core/memory/address_space_internal.h`, which retains one complete Memory projection and its placement metadata
- `struct dma_binding` in `core/dma.c`, which attaches one DMA source to one device address space

Physical ownership flows upward. Anonymous backing obtains extents from the PMM. A Memory retains its backing through a root or its parent chain. An active Mapping retains its Memory. CPU and IOMMU page tables translate the backing but do not own its data pages.

Quota accounting follows the same anonymous-storage lifetime without depending on allocator-capability records. A MemoryAllocator owns a `memory_charge`, a derived allocator owns a child charge that retains its parent. An anonymous backing created through that allocator retains the charge directly. Allocating the backing reserves page-rounded logical capacity in its charge and every ancestor. Materializing or returning a PMM extent changes physical usage in the same chain. Final backing release first returns materialized usage, then logical capacity, and finally drops its charge reference. Thus allocator capabilities may disappear while their already-created Memory objects remain correctly accounted.

The public capability handlers in `kernel/src/capability/memory_allocator.c`, `memory.c`, `address_space.c`, and `dma.c` add authorization and publication lifetimes around these core records. They do not replace the core ownership rules.

## Guarantees and boundaries

Anonymous Memory reads as zero before materialization. Writes and eligible CPU faults materialize storage. Process Mapping creation remains lazy. Nonzero-access IOMMU mappings are materialized and installed before map publication. A zero-access process or translated IOMMU Mapping reserves an address range without creating translations. Direct DMA is different: it still materializes the complete Memory into a contiguous physical run and places the Mapping at that physical address, even when access is zero.

The subsystem has no swapping, copy-on-write, file-backed memory, page reclamation, or NUMA policy. Physical allocation is contiguous first-fit within normalized ranges and performs no compaction. Quotas govern normal anonymous Memory capacity, they do not reserve PMM pages, constrain fixed physical claims, or account for kernel metadata.

The conceptual memory and isolation goals remain in the [architectural principles](../../../architecture/principles.md). These pages describe current implementation behavior.
