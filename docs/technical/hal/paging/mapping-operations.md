# Mapping operations

Every mutating operation validates request geometry and architecture-specific limits before updating page tables. Requests must be nonempty and aligned to 4 KiB in virtual address, physical address where present, and size. The backends check arithmetic overflow, supported flags and memory types, physical-address limits where relevant, and the complete virtual interval. x86_64, RISC-V, and LoongArch require sign-extended canonical endpoints. AArch64 requires the complete interval to remain within either the TTBR0 or TTBR1 prefix. No request can cross the gap between address-space halves.

The backend then holds `paging_lock` for the entire walk, transaction, invalidation, and commit or rollback.

Process paging spaces may query the shared kernel half but cannot mutate it. Map, remap, protect, and unmap reject an upper-half request unless the target is the kernel paging space.

## Mapping a range

`hal_paging_map()` follows this path:

1. Select the largest supported leaf aligned at both virtual and physical addresses and no larger than the remaining range.
2. Walk from the root to that level.
3. Allocate and zero missing intermediate tables.
4. Reject an existing leaf or table in the target slot.
5. Record the old slot before installing the leaf.
6. Continue until the complete request is represented.
7. Commit the transaction, or restore every recorded slot and free newly allocated tables on failure.

The leaf selectors are `x86_leaf_size()`, `aarch64_leaf_size()`, `riscv_leaf_size()`, and `loongarch_leaf_size()`. x86_64 and AArch64 cap automatic selection at 1 GiB. LoongArch chooses only 2 MiB or 4 KiB. RISC-V may choose any leaf advertised by its active mode.

Map is conflict-free rather than replacing. If any target slot is occupied, the complete operation fails and earlier leaves from the same request are removed by rollback. Core fault handling relies on this behavior, then may retry a smaller run when a large present run conflicts. See `map_present_run_locked()` in `core/memory/address_space.c`.

## Querying

`hal_paging_query()` holds the paging lock and walks until it finds a native leaf. An absent entry, invalid descriptor, noncanonical address, or malformed level-zero table returns `false`. When `out_translation` is null, a successful walk still reports presence without constructing output.

The returned physical address includes the offset within a large leaf. `leaf_size` reports the actual native leaf, not the request size that originally created it.

## Splitting large leaves

Protect, unmap, and remap must operate on an exact requested range. Their prepare or recursive remap pass splits a large leaf when the request covers only part of it or when a new physical target is not aligned to that leaf.

A split allocates one child table, fills all 512 entries with equivalent smaller translations, records the allocation for abort, and replaces the parent leaf with a table descriptor. Attribute conversions are architecture-specific:

- x86_64 moves the large-leaf PAT bit to the 4 KiB PAT position when splitting to level zero.
- AArch64 adds the page descriptor bit to level-zero children.
- RISC-V preserves the non-PPN bits.
- LoongArch supports only a 2 MiB to 4 KiB split and converts the huge global bit to the ordinary global bit.

Splits are not coalesced later. A one-page protection change permanently leaves the original large region represented by smaller leaves until the hierarchy is destroyed.

## Protection and unmapping

`hal_paging_protect()` and `hal_paging_unmap()` first require every part of the requested interval to resolve to a leaf. A hole fails before page tables change. Protect splits partial large leaves, records every affected leaf, and replaces only native protection bits. It preserves physical addresses and memory types. Unmap records and clears leaves. If an unmap empties a child table, the parent entry is recorded as a retirement and cleared recursively.

## Remapping

`hal_paging_remap()` preserves protection and memory-type bits while replacing physical fields with a contiguous target run. Like protect and unmap, it requires every portion of the range to resolve to a leaf. A hole fails the complete request.

`test/platform/paging_range_test.c` covers valid lower and upper ranges for sign-extended and split address spaces, invalid endpoints, gap crossing, empty ranges, and overflow. Architecture builds verify that map, remap, protect, and unmap use the matching predicate with their configured virtual-address width.

For each leaf, `x86_remap_range()`, `aarch64_remap_range()`, `riscv_remap_range()`, or `loongarch_remap_range()` either updates the aligned physical field or splits and recurses. A later hole or allocation failure rolls earlier physical changes back.

## Physical and hierarchy ownership

Unmap and remap never release data pages. Empty page-table pages can be retired by unmap and freed only after invalidation completes. Protect never changes memory ownership. The core mapping and Memory records remain responsible for keeping the backing extent alive through these operations.
