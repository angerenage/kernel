# Concurrency, failures, and tests

## Serialization and lifetime

Core has one IRQ-saving `dma_controller.lock` per descriptor. It protects context free-list state and the active binding registry. Binding calls enter the HAL while this lock is held.

An attached source begins in an unquiesced state. The portable DMA layer blocks detach until the binding owner declares that the device has stopped DMA. The transition is tracked independently for every binding and is shared by translated and direct DMA. Mapping removal and permission reduction remain available for completed buffers while the source stays attached. The caller is responsible for ensuring that the hardware no longer references each affected range.

Losing the source capability does not manufacture that declaration. An unquiesced attachment remains quarantined with its source claim until the remaining binding authority performs quiescence and detach. This favors retained isolation state over reclaiming memory that hardware may still address.

Each hardware controller also has an architecture `operation_lock` implemented as an atomic spin word. It serializes controller registers, command queue producers, source tables, I/O page-table mutation, and controller-owned PMM allocations. Mapping calls reach this lock while the device AddressSpace lock is held.

Page-table writes are published before invalidation. VT-d, AMD, SMMUv3, and RISC-V publish the native source entry's valid word last on attach and clear it first on detach. LoongArch programs and clears `EIVDB` attachment slots instead. Controller-specific completion occurs before reclaimed source tables or page-table pages are returned to the PMM.

`struct hal_iommu_attachment_state` records the controller identity and source ID. LoongArch also records hardware slot and context. This prevents a detach request from using attachment state with a different controller or source.

## Recoverable failures

These failures return `false` without activating the requested operation:

- invalid descriptor geometry or unsupported hardware features before activation
- MMIO mapping failure, with any newly mapped prefix removed
- PMM allocation or address-mask failure
- invalid access, alignment, range, source ID, context ID, or controller identity
- mapping overlap, unmap or protect holes, and duplicate attachment
- page-table transaction allocation or record failure, after rollback
- lack of a free LoongArch attachment slot

## Fatal hardware failures

Once hardware-visible state depends on synchronization, failure is treated as an invariant loss. Page-table sync failure, source-entry invalidation failure, queue completion timeout, active controller disable failure, and mandatory rollback invalidation call `hcf()`.

The HAL therefore does not provide degraded operation after a stuck IOMMU. Each clock tick consumes at most 64 records per initialized controller, which bounds interrupt work while allowing a backlog to continue on later ticks. Translation faults quarantine the affected source and retain the latest diagnostic. They never convert the source to direct DMA. An unreadable queue or detected event loss is fatal because continued execution would discard isolation evidence.

## Current limits

- CPU cache synchronization and IOMMU invalidation are separate operations. Mapping does not imply buffer ownership transfer.
- The shared engine has no public translation query and does not detect hardware modification of its tables.
- LoongArch IOMMUv1 has no pollable fault-record contract in its published specification. Its HAL poll operation returns no records rather than inferring undocumented source or acknowledgement fields.

## Test coverage

`test/dma/iommu.c` uses `test/mocks/hal/iommu.c` to cover geometry validation, full-width IDs and addresses, context validation, large-leaf choice, partial large-leaf splitting, hole rejection, protection, duplicate attachment, detach blocking, and clean teardown. These cases validate the HAL contract through the mock. They do not execute `platforms/iommu_page_table.c`.

`test/dma/dma.c` covers descriptor enumeration, safe direct fallback, routing failure, lazy initialization, controller shutdown, context uniqueness and reuse, context exhaustion, binding recovery, live buffer retirement, quiescence enforcement, device reservations, fragmented projection, prefix rollback, IOMMU-granule materialization, buffer cache synchronization, and fault polling quarantine.

`test/platform/iommu_page_table_test.c` exercises shared page-table behavior directly. It verifies empty-root cache publication, complete MMIO mapping, and rollback when a later MMIO page cannot be mapped.

`test/platform/riscv64/rimt_test.c` exercises RIMT requester translation and rejects mappings whose destination offset does not name an IOMMU node.

`test/platform/x86_64/iommu_routing_test.c` exercises VT-d include-all and one-hop endpoint ownership, AMD segment ownership, ignored non-PCI scopes, and fail-closed malformed or unsupported scope records.

`test/kernel_capability/dma.c` covers DMA resource rights, exclusive source claims, PCI resolution, device AddressSpace operations, binding publication, response rollback, recovery, and automatic detach when source authority disappears.

`kernel/test/selftests/iommu.c` enumerates real descriptors and runs `kernel_selftest_iommu_exercise_controller()` for each. It initializes and deinitializes the controller, validates geometry, maps and protects a minimum leaf, tests advertised large-leaf splitting, unmaps, and checks PMM accounting. The `kernel.selftest.iommu` option can require one backend kind.

The hardware selftest does not attach a real requester. It does not generate DMA traffic, translation faults, queue saturation, invalidation timeout, concurrent mapping, or a controller reset. Hosted DMA tests inject a HAL fault record and verify polling, quarantine, and retained diagnostics. Architecture firmware routing is covered by parser tests and discovery expectations. QEMU SATA and USB boot paths provide integration coverage during manual validation, but they are not part of the in-kernel selftest runner.

## Source map

- Contract and concrete states: `include/hal/iommu.h`
- Portable DMA manager: `include/core/dma.h` and `core/dma.c`
- Shared page tables: `platforms/iommu_page_table.h` and `platforms/iommu_page_table.c`
- Device Mapping projection: `core/memory/address_space.c`
- x86: `platforms/pc_x86_64/hal/iommu/`
- AArch64: `platforms/pc_aarch64/hal/iommu/`
- RISC-V: `platforms/pc_riscv64/hal/iommu/`
- LoongArch: `platforms/pc_loongarch64/hal/iommu/`
- Capability provider: `kernel/src/capability/dma.c`
