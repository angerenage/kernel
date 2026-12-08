# Faults and address transfer

Demand paging and safe userspace access share the Mapping registry but take different data paths. Faults install CPU translations. Kernel copies operate on Memory backing directly and do not dereference userspace virtual addresses.

## Resolving a process fault

Architecture exception code passes an address, fault classification, requested access, and privilege mode to `address_space_handle_current_fault()`.

- x86 uses `core_handle_exception()` in `core/exception.c` after platform decoding.
- AArch64 and LoongArch classify translation and protection faults in their interrupt implementations.
- RISC-V passes `ADDRESS_SPACE_FAULT_UNCLASSIFIED`, which the common code classifies by querying the current page table.

For an eligible not-present fault, `address_space_resolve_fault()` performs these steps:

1. Validate that the space is an initialized process space and that the requested access is one nonempty valid mask.
2. Lock `space->lock` and find the Mapping containing the fault address. Guards are not returned.
3. Require the Mapping access to include every requested bit.
4. Round the Mapping-relative offset down to the minimum paging leaf.
5. `address_space_resolve_process_locked()` accepts an already present translation without changing backing.
6. Otherwise it materializes exactly one minimum leaf with contiguous physical storage.
7. `map_fault_leaf_locked()` searches the HAL leaf-size mask from largest to smallest. It installs the largest aligned, fully present, physically contiguous leaf that contains the fault and remains inside the Mapping.

One fault installs at most one supported leaf. It can map more than the minimum leaf when existing backing contiguity and alignment permit it. Executable installation synchronizes the selected physical run before publishing the translation.

If the current user-space lookup fails during a kernel-mode fault, `address_space_handle_current_fault()` also tries the kernel address space. A handled fault returns to the interrupted context.

A user-mode protection, invalid, or unresolved not-present fault terminates the current process with the corresponding memory exit code. An unresolved kernel-mode fault returns false to the architecture exception path, which treats it as a kernel exception.

## Failure and materialization boundary

Backing materialization commits before `hal_paging_map()` is called. If page-table allocation or map installation then fails, the physical backing remains present and zeroed. A later fault can retry translation installation without reallocating the data page.

This is explicitly covered by `failed_pte_install_keeps_materialized_memory` in `test/address_space/architecture.c`. It is current behavior, not an all-layer transaction.

## Prefaulting

`address_space_prefault()` materializes an aligned Mapping-relative range, then walks it under `space->lock`.

- Existing translations are skipped by their reported leaf coverage.
- Missing translations are installed from the largest contiguous present run that the HAL accepts.
- If a large run fails to map and only one minimum leaf is required for progress, `map_present_run_locked()` retries that first minimum leaf.

Prefault requires a nonzero Mapping access. It does not check one specific requested access because it is preparing the Mapping's current permissions.

`address_space_prefault_ex()` exposes the detailed result. Invalid requests and clean materialization failure are distinct from `ADDRESS_SPACE_PREFAULT_PARTIAL`, which reports that valid backing or translations may remain after a later installation failure. `address_space_prefault()` remains a boolean wrapper for callers that need only complete success.

## Logical address transfer

`core/memory/address_transfer.c` implements validation and copies for process address spaces. `include/core/address_transfer.h` defines its result codes and access flags.

`locate_locked()` requires an initialized process space, finds the Mapping, rejects the kernel space when `ADDRESS_TRANSFER_USER` is requested, requires transferable normal Memory, and checks requested read, write, or execute access against current Mapping access.

`address_space_validate_range()` checks address overflow and walks adjacent Mappings until the complete byte range is covered. A gap, guard, wrong permission, device Memory, or non-CPU-accessible external Memory fails with a distinct internal result.

`ADDRESS_TRANSFER_PRESENT` requires translations to cover the full requested range. `ADDRESS_TRANSFER_FAULT_IN` resolves each missing part instead. Validation advances by the leaf coverage reported by the HAL, so a large translation is checked once while a range of minimum leaves is visited leaf by leaf. The flags are mutually exclusive.

`ADDRESS_TRANSFER_PARTIAL` reports a failed operation that may have retained faulted backing, installed translations, or copied bytes. Callers can distinguish it from validation failures that occur before side effects. Syscall conversion reports both partial and clean fault failures as `SYSCALL_STATUS_FAILED`.

## Copy paths

`address_space_copy_from()` and `address_space_copy_to()` first validate the entire range, then keep `space->lock` while walking Mapping chunks. They call `memory_read()` or `memory_write()` on each Mapping's backing.

This has two deliberate consequences:

- Copying does not dereference the process virtual address and does not require user page-table entries.
- Reading a hole yields zero. Writing a hole materializes backing but does not install a user translation.

`address_space_copy_between()` locks both spaces in pointer-address order to avoid ABBA deadlock. It copies through a 256-byte kernel buffer. When source and destination overlap in the same space and destination starts inside the source, it walks backward, giving `memmove()` semantics.

Validation before copying prevents permission or coverage failure after a prefix was copied. Allocation or backing failure during a write can still occur after earlier chunks were written. There is no data rollback, and the result is `ADDRESS_TRANSFER_PARTIAL` when retained copy work is possible.

Typed read and write helpers are thin wrappers over these copies. A zero-size validation or copy succeeds before checking the space or pointers.

`core/syscall/syscall.c` converts transfer failures. Fault-in failure becomes `SYSCALL_STATUS_FAILED`. Invalid arguments, overflow, missing mappings, kernel-space rejection, and access denial become `SYSCALL_STATUS_BAD_ARGUMENT`. When no user address space is active, syscall helpers use direct kernel pointers instead.

## Tests

- `test/address_transfer/logical.c` verifies implicit zero reads, writes without PTE creation, cross-Mapping copies, protection, overlap semantics, complete fault-in coverage, and partial fault reporting.
- `test/address_space/architecture.c` verifies large-leaf selection, one-leaf fault scope, shared backing, protect-none behavior, executable cache synchronization, failed map retention, and detailed prefault failure.
- `test/memory_backing/backing.c` covers zero synthesis and write materialization beneath the transfer layer.
- `test/exception/page_fault.c` and `kernel/test/selftests/address_space.c` cover exception dispatch and active-HAL demand mapping.

Continue with [address spaces and mappings](address-spaces-and-mappings.md) and [concurrency, rollback, and limits](concurrency-and-cleanup.md).
