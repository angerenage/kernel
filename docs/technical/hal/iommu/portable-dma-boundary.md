# Portable DMA and IOMMU boundary

Portable DMA management and hardware translation meet at `include/hal/iommu.h`. The ownership split is strict because core code must be able to manage sources and Memory objects without knowing a controller format, while the HAL must be able to program translations without owning mapped data.

## Responsibility split

| Mechanism | Owner |
| --- | --- |
| Controller enumeration records and lazy initialization | `core/dma.c` |
| Opaque source tokens and PCI source routing | `core/dma.c` |
| Context identifier allocation and reuse | `core/dma.c` |
| Device AddressSpaces, Mapping placement, and backing retention | Core memory |
| Source binding records and reference counts | `core/dma.c` |
| Direct-DMA fallback | `core/dma.c` |
| Translation hierarchy and controller state | IOMMU HAL |
| Source attachment and invalidation commands | IOMMU HAL |
| Source and AddressSpace authorization | Kernel capability provider |

The complete portable object model and its lifetime rules are documented in [DMA and IOMMU mappings](../../core/memory/dma-and-iommu.md). This page records only the calls that cross the boundary.

## Translation-space boundary

For a translated device AddressSpace, `dma_address_space_create()` allocates a nonzero context identifier, then calls `hal_iommu_space_init()`. Core supplies the identifier and retains the returned `struct hal_iommu_space_state` inside the AddressSpace.

Core materializes Memory and divides it into physically contiguous runs. It passes those runs to `hal_iommu_map()`, `hal_iommu_protect()`, and `hal_iommu_unmap()`. The HAL validates controller geometry, mutates its page tables, and completes the required hardware invalidation. It never retains or releases the Memory object.

Final AddressSpace release first removes every active translation. It calls `hal_iommu_space_deinit()` only after the space is empty, then returns the context identifier to core's allocator. An unmap failure during final destruction is fatal because freeing backing while hardware can still access it would violate source isolation.

## Source attachment boundary

`dma_bind()` retains the device AddressSpace and asks `hal_iommu_attach()` to associate the source with its translation space. `dma_unbind()` asks `hal_iommu_detach()` to block or remove that association before core releases the AddressSpace reference.

The HAL owns the hardware source-table transition. Core owns duplicate-binding rejection, binding activity state, and reference lifetime. Capability cleanup recovers and unbinds an active source before releasing its exclusive claim.

Direct-DMA sources follow the same core binding and capability lifetime, but they make no HAL attachment or mapping calls. Their I/O address is the physical address of one contiguous materialization.

## Cache synchronization boundary

IOMMU invalidation publishes translation changes. It does not transfer data-cache ownership for a DMA buffer.

`dma_mapping_sync()` validates the Mapping and complete Memory span first, then calls `hal_cache_sync_for_device()` or `hal_cache_sync_for_cpu()` for each present run. A later cache-operation failure cannot undo earlier completed runs. Cache behavior is documented in [cache maintenance](../support/cache-maintenance.md).

## Invariants

- Core retains mapped Memory for the full lifetime of every installed translation.
- The HAL owns translation tables but not mapped physical pages.
- Detachment completes before core drops the binding's AddressSpace reference.
- Page-table invalidation and data-cache synchronization are separate operations.
- Direct DMA preserves authority and lifetime rules without providing hardware permission enforcement.
