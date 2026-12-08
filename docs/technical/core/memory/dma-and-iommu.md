# DMA and IOMMU mappings

`core/dma.c` manages discovered IOMMU controllers, DMA source identifiers, device address spaces, and source bindings. Sources routed through an IOMMU use translated addresses, while unrouted PCI requesters use direct DMA. Device Mapping placement is implemented with the common registry in `core/memory/address_space.c`.

Controller discovery, native translation formats, source tables, command queues, attachment, and invalidation are documented in the [HAL IOMMU implementation](../../hal/iommu/index.md).

## Controller discovery and source tokens

`dma_init()` records the descriptors returned by `hal_iommu_controller_at()`. It rejects zero or duplicate register addresses but initializes physical controllers lazily when a source is first validated. `dma_shutdown()` accepts an idle registry only after every binding and translated device space has been released. It then disables initialized controllers in reverse order and releases registry storage.

A `dma_source_t` encodes controller index in the high 32 bits and local source ID in the low 32 bits. It is an opaque name, not authority. `kernel/src/capability/dma.c` requires a claimed DMA-source capability before userspace can create a compatible address space or bind the source.

An unrouted PCI requester becomes a direct source with `DMA_DIRECT_CONTROLLER_INDEX`. The synthetic controller reports the `HAL_IOMMU_KIND_DIRECT` kind, uses the PMM granule and native pointer width, and has no IOMMU page tables.

## Device address-space creation

`dma_address_space_create()` validates and initializes the selected controller, then allocates one PMM granule for `struct address_space`. A translated space obtains a nonzero context ID and initializes `struct hal_iommu_space_state`. Context IDs come from a monotonically increasing counter or a free-ID stack.

Free-ID capacity is reserved before an ID is first issued, so final device-space release can return the ID without allocation. Growth of the free-ID array happens outside `controller->lock` and is conditionally published after reacquiring it.

The address interval begins at one minimum IOMMU leaf so I/O address zero remains the automatic-placement sentinel. The end is derived from the controller's I/O address width.

Device spaces are independently reference counted. Final `address_space_device_release()` destroys their Mappings and frees the address-space PMM page. For translated spaces, it also deinitializes the empty IOMMU space and returns its context ID. Direct spaces have no IOMMU hierarchy or context ID to release.

## Translated device mappings

For a physical IOMMU, `address_space_map()` rejects execute access and checks whether the controller can represent the requested read and write mask. Access zero is a reservation only. It does not require physical compatibility or create translations.

For nonzero access, mapping follows this sequence:

1. Determine the physical-address limit from `hal_iommu_info`.
2. `device_materialize_memory()` checks existing spans at the IOMMU granule and materializes holes.
3. If one large contiguous materialization fails, `device_materialize_range()` recursively splits it on granule boundaries. The resulting complete Memory may be physically fragmented between IOMMU leaves.
4. Create and place the Mapping under `space->lock`.
5. `device_map_projection_locked()` walks contiguous present runs and calls `hal_iommu_map()` for each run.
6. If a later run fails, unmap the successfully installed prefix, remove the Mapping registry entry, and release its Memory and descriptor references.

Backing materialization is not undone when later placement or IOMMU installation fails. IOMMU translation publication is rolled back, while anonymous pages remain owned by the Memory.

Changing access from zero to nonzero performs the deferred materialization and projection. Nonzero to nonzero uses `hal_iommu_protect()`. Nonzero to zero unmaps translations but retains the reservation and backing. Mapping protection and removal remain available while a source is attached so drivers can retire completed transfer buffers without detaching the device. The caller must first ensure that the device no longer references the affected range.

The common IOMMU page-table engine in `platforms/iommu_page_table.c` supports Intel VT-d, AMD, Arm stage 2, RISC-V, and LoongArch formats. Map, protect, and unmap validate complete coverage and use `struct paging_transaction` to restore slots and table ownership on failure. `mapped_size` prevents deinitializing a nonempty space.

Controller-specific code supplies invalidation, attach, and detach operations. Public interfaces and concrete state are in `include/hal/iommu.h`.

## Direct DMA mappings

A direct device Mapping requires the complete Memory to materialize as one physically contiguous run aligned to the requested Mapping alignment, even when its requested access is zero. Its I/O address is exactly that physical base. Automatic placement selects that address. A nonzero requested address is accepted only when it equals the physical base because the direct backend cannot translate another I/O address. Physical address zero is rejected because zero is also the automatic-placement sentinel. There are no IOMMU map, protect, or unmap calls.

Execute is rejected. Read and write permissions, including access zero, remain metadata because the direct backend cannot enforce DMA access restrictions in hardware.

## Source binding lifetime

`dma_bind()` allocates `struct dma_binding` outside the controller lock, retains the device space, and then rejects duplicate active bindings for the source. Translated sources call `hal_iommu_attach()`. Direct sources only enter the registry.

An active Binding starts with two references. One belongs to the controller registry and one to the caller. `dma_binding_recover()` obtains another caller reference while the Binding remains active.

The binding owner calls `dma_binding_quiesce()` only after the device has stopped issuing DMA. The transition records that detaching the source is safe. It is required before detach and cannot be repeated.

The clock path calls `dma_fault_poll()` to drain a bounded number of records from each initialized physical controller. The latest valid source, address, reason, flags, and monotonic sequence are retained even when the source has no active binding. A matching active binding becomes faulted. `dma_fault_report()` provides the same allocation-free core transition for consumers that receive a record outside polling, while `dma_fault_query()` returns the retained controller diagnostic. A faulted binding cannot declare quiescence or detach, so its attachment, device space, mappings, and source claim remain quarantined.

`dma_unbind()` rejects a binding that has not reached the quiesced state. It calls `hal_iommu_detach()` for a translated source, or performs no hardware operation for a direct source. It then removes the Binding from the controller list, marks it inactive, releases its device-space reference, and drops the registry reference. Final Binding release is an invariant violation if it is still active.

Destroying the claimed DMA-source capability does not assert that an active device has stopped. If its binding is still unquiesced, `kernel/src/capability/dma.c` keeps the source claim and attachment quarantined until the binding capability completes quiescence and detach. Normal drivers stop their hardware first. The AHCI driver stops all command engines before releasing DMA buffers, while the xHCI driver stops the controller or disables PCI bus mastering before doing so. A failed hardware stop leaves mappings and attachment intact.

## Cache synchronization

`dma_mapping_sync()` accepts only an active nonzero-access device Mapping and an IOMMU-granule-aligned subrange. It retains the device space while validating ownership, then retains the Memory and releases the space before cache work.

The Memory must be transferable normal memory. A first pass verifies that every span is present and direct-map addressable. A second pass calls `hal_cache_sync_for_device()` or `hal_cache_sync_for_cpu()` for each span.

The validation pass prevents cache operations when the range contains a hole. If a HAL cache operation itself fails on a later span, earlier cache operations are not reversible and the function returns false.

## Limits and tests

Controller geometry limits I/O width, physical width, leaf sizes, context count, source count, and exact access combinations. There is no automatic bounce buffering for inaccessible physical addresses. IOMMU mappings must use materialized Memory whose physical addresses fit the selected controller.

- `test/dma/dma.c` covers lazy controller initialization, controller shutdown, context reuse and exhaustion, direct DMA, deferred reservations, fragmented mappings, prefix rollback, live buffer retirement, binding quiescence, and cache sync.
- `test/dma/iommu.c` covers geometry, large leaves, transactional holes, protection, attachment, and teardown.
- `test/kernel_capability/dma.c` covers source authority, exclusive claims, map and sync operations, recovery, rollback, and automatic detach.
- `kernel/test/selftests/iommu.c` exercises discovered hardware controllers and their reported contract.

Continue with [concurrency, rollback, and limits](concurrency-and-cleanup.md).
