# Architecture differences and test boundaries

## Operational comparison

| Property | x86_64 | AArch64 | RISC-V | LoongArch |
|---|---|---|---|---|
| Process kernel mapping | Copied upper root entries | Shared upper root | Copied upper root entries | Shared upper root |
| Address-space tag use | PCID zero | No ASID assigned by HAL | Captured ASID reused | No tag managed by HAL |
| Successful map invalidation | None | Range broadcast | Local and SBI remote | Complete broadcast |
| Leaf-only remote invalidation | Active CPUs only | Inner-shareable broadcast | All online CPUs | Complete flush on all online CPUs |
| Hierarchy invalidation | Same requested range or CR3 reload | Complete for break-before-make | Complete when hierarchy changed | Always complete |
| Cross-CPU failure | Fatal | No reported failure | Fatal SBI error | Fatal |

## Verified invariants

- A page-table slot is recorded before mutation.
- Newly allocated table pages remain owned by the transaction until commit.
- Detached empty tables remain allocated until invalidation and commit.
- Rollback restores slots in reverse order before newly allocated tables are freed.
- All page-table walks and mutations use the backend paging lock.
- Process-space destruction frees only private lower hierarchy.
- Mapped data-page ownership remains in core Memory objects.
- Remap preserves native flags and cache attributes.

## Current limitations

- No backend coalesces split leaves back into a large leaf.
- x86_64 leaves USER set on ancestor entries after protection removes userspace access from descendants. Leaf enforcement remains in place.
- AArch64 supports only existing 4 KiB granules and rejects 52-bit descriptor modes.
- RISC-V relies on SBI RFENCE for every remote invalidation and has no fallback.
- LoongArch always broadcasts a complete TLB invalidation and implements only 4 KiB and 2 MiB leaves.

## Test coverage

`kernel/test/selftests/address_space.c` contains the architecture-backed paging test. `large_leaf_split`:

- creates and activates a private paging space
- maps the smallest supported large leaf
- verifies access through the hardware translation
- remaps one 4 KiB page and checks that the leaf split
- protects and unmaps individual pages
- verifies rollback when a remap reaches a hole
- verifies map-conflict rollback and PMM accounting
- checks that unmapping the split region releases intermediate tables

The same file's `demand_maps_and_releases` test covers the core demand-map and protect path in the kernel space.

`kernel/test/selftests/cpu.c` runs `kernel_selftest_cpu_sync_during_irq_disabled_lock_wait` on AArch64 and LoongArch when another CPU is online. It repeatedly protects a mapping while the target CPU is waiting with interrupts disabled, checking that paging synchronization still completes through the architecture's synchronization path. There is no equivalent paging shootdown selftest registered for x86_64 or RISC-V.

Native tests under `test/address_space/` use `test/address_space/mock_paging.c`. They validate core address-space behavior but do not execute native descriptors, activation, TLB invalidation, or the shared transaction implementation. No isolated unit test directly drives `platforms/paging_transaction.c`.

Memory-type encodings, unsupported CPU format rejection, AArch64 break-before-make, x86_64 active-space targeting, SBI error behavior, and destruction of active spaces are not directly covered by the identified tests.

## Source map

- Contract: `include/hal/paging.h`
- Shared transaction log: `platforms/paging_transaction.h` and `platforms/paging_transaction.c`
- x86_64 backend: `platforms/pc_x86_64/hal/paging.c`
- AArch64 backend: `platforms/pc_aarch64/hal/paging.c`
- RISC-V backend: `platforms/pc_riscv64/hal/paging.c`
- LoongArch backend: `platforms/pc_loongarch64/hal/paging.c`
- Core consumer: `core/memory/address_space.c`
- Architecture-backed tests: `kernel/test/selftests/address_space.c` and `kernel/test/selftests/cpu.c`
