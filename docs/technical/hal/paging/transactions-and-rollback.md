# Transactions and rollback

`platforms/paging_transaction.c` provides the change log shared by CPU paging and the IOMMU page-table utility. CPU backends use it so a request spanning multiple leaves either leaves the requested final state or restores every recorded descriptor.

## Records and storage

`struct paging_transaction_record` stores:

- the address of one 64-bit page-table slot
- the slot value before the change
- an optional newly allocated table to free on abort
- an optional detached table to free on commit

`paging_transaction_record()` marks a new table as `rollback_free`. `paging_transaction_retire()` marks an old empty table as `commit_free`. Either kind sets `hierarchy_changed`.

The transaction contains 32 inline records. Further records are stored in PMM allocation-granule pages linked newest to oldest. A request has no fixed descriptor count, but it can fail when the PMM cannot allocate another log page. `hal_paging_init()` rejects a PMM geometry in which a log page cannot hold one record.

## Mutation rule

A backend records a slot before changing it. When an intermediate-table allocation succeeds but recording fails, the backend frees that table immediately and leaves the parent slot unchanged. When retirement recording fails, the old parent remains attached. These orderings prevent an untracked table from becoming reachable or detached.

The transaction log itself is accessed through the direct map and protected by the backend paging lock. It has no independent locking.

## Successful completion

After page-table stores and the required TLB synchronization:

1. `paging_transaction_commit()` frees every `commit_free` table.
2. It frees overflow log pages.
3. It clears the inline count and hierarchy flag.

Newly allocated hierarchy remains attached. Old empty hierarchy is not released until CPUs can no longer use translations or page-walk references derived from it. Every PMM release is checked. Rejection enters the platform halt path because continuing would leave page-table ownership and physical-memory accounting inconsistent.

## Failed completion

Failure follows three phases:

1. `paging_transaction_rollback()` restores slot values in reverse record order.
2. The backend invalidates translations again so restored descriptors are observed and detached new tables are no longer usable by hardware.
3. `paging_transaction_abort()` frees every `rollback_free` table and all overflow log pages.

Rollback deliberately does not free tables. The second invalidation before abort is a required use-after-free barrier, documented in `paging_transaction_rollback()`.

The same checked release policy covers transaction log pages, immediate split rollback, paging-space creation rollback, and recursive hierarchy destruction. `test/platform/paging_transaction_test.c` verifies that commit and abort cannot silently ignore a rejected release.

x86_64, RISC-V, and LoongArch restore by assigning the old slot. AArch64 uses `aarch64_transaction_restore()` because valid-to-valid descriptor changes require break-before-make. It may perform a complete inner-shareable invalidation while restoring an entry, then the operation performs its final failure invalidation.

## Operation-specific ordering

Map differs slightly because successful insertion does not retire old tables:

- x86_64 commits a successful map without invalidation. A failed map restores the hierarchy, invalidates the request range, then frees new tables.
- AArch64, RISC-V, and LoongArch invalidate on successful map as well. Their failure paths restore, invalidate again, then abort.

Unmap, protect, and remap invalidate before commit on every backend. If they fail, they restore and invalidate a second time before abort.

## Example: partial remap failure

Suppose two adjacent pages are remapped and the second is a hole.

1. The first leaf is recorded and retargeted.
2. The walk reaches the hole and returns failure.
3. The backend invalidates the requested range as required by its architecture.
4. Rollback restores the first leaf's original physical field.
5. A second invalidation removes the temporary target from all relevant CPUs.
6. Abort frees any child tables created by splitting and releases log storage.

`kernel/test/selftests/address_space.c` exercises this case after splitting a large leaf. It verifies that the first page retains its prior target, flags, and memory type.
