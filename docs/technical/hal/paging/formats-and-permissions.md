# Formats, permissions, and memory types

All four backends use 64-bit entries and 512-entry, 4 KiB tables. The common shape ends there. Leaf detection, root selection, permitted attributes, and cache encoding remain architecture-specific.

## Translation formats

| Architecture | Active format | Root arrangement | Advertised leaf sizes |
|---|---|---|---|
| x86_64 | Existing 4-level or 5-level mode from `CR4.LA57` | One `CR3` root | 4 KiB, 2 MiB, optional 1 GiB |
| AArch64 | Existing 4 KiB `TCR_EL1` granules, up to four levels and 48 VA bits | `TTBR0_EL1` for lower addresses, `TTBR1_EL1` for upper addresses | 4 KiB, 2 MiB, 1 GiB |
| RISC-V | Existing Sv39, Sv48, or Sv57 mode from `satp` | One `satp` root | Every level in the active mode |
| LoongArch | Four levels configured at shifts 12, 21, 30, and 39 | `PGDL` for lower addresses, `PGDH` for upper addresses | 4 KiB and 2 MiB |

x86_64 discovers the physical-address width with CPUID and rejects widths outside 12 through 52 bits. It uses `PRESENT` to distinguish empty entries and `LARGE` at nonzero levels. One-gibibyte leaves are advertised only when CPUID reports support. `hal_paging_map()` caps its leaf choice at 1 GiB even in five-level mode. See `x86_paging_levels()`, `x86_query_entry()`, and `hal_paging_init()` in `platforms/pc_x86_64/hal/paging.c`.

AArch64 derives lower and upper VA widths independently from `TCR_EL1`. `aarch64_walk_params_for_space()` requires 4 KiB granules, canonical addresses, one through four levels, and at most 48 VA bits. `aarch64_physical_bits()` rejects `TCR_EL1.DS` and the 52-bit descriptor formats because LPA and LPA2 are not implemented. Level-zero pages use the descriptor table bit as the page encoding. Higher leaves are block descriptors.

RISC-V reads the active `satp.MODE`, then advertises every legal leaf level. Sv39 therefore exposes 4 KiB, 2 MiB, and 1 GiB leaves. Sv48 adds 512 GiB and Sv57 adds 256 TiB. A PTE with any of R, W, or X set is a leaf. A valid PTE without those bits is a table pointer. `riscv_virtual_address_valid()` enforces sign extension for the active mode.

LoongArch obtains PALEN and VALEN from CPUCFG word 1. It accepts PALEN 40 through 60 and VALEN 40 through 48. `hal_paging_init()` programs `PWCL`, `PWCH`, and `STLBPS` for four-level, 4 KiB walking. Only level 1 may be a huge leaf, identified by `LOONGARCH_PTE_H`. Higher levels are always tables in this implementation.

## Architecture-neutral flags

The interface flags are `HAL_PAGE_READ`, `WRITE`, `EXEC`, `GLOBAL`, and `USER`. Support checks are not uniform:

- x86_64 and AArch64 require `READ`. x86_64 also rejects `GLOBAL` unless PGE was enabled.
- RISC-V requires at least one of R, W, or X and rejects W without R.
- LoongArch accepts any subset, including no access flags. It encodes read denial with NR and execute denial with NX.

x86_64 has no leaf read-disable bit, so every present leaf is reported with `READ`. AArch64 chooses EL0 or EL1 AP encodings and uses UXN and PXN separately. A userspace leaf is always PXN. A kernel leaf is always UXN. RISC-V maps the common flags directly to R, W, X, U, and G and sets A eagerly. Writable leaves also receive D. LoongArch selects PLV3 or PLV0, W and D, NR, NX, and the leaf-size-specific global bit.

On x86_64, `x86_walk_to_level()` adds USER to ancestor entries when a userspace leaf is created. Protection changes can also add USER to ancestors. Removing USER from all descendant leaves does not clear it from ancestors. Leaf permissions still deny userspace access, but the hierarchy remains more permissive than necessary.

## Memory types

`hal_paging_memory_type_supported()` is intended to say whether a type can be encoded exactly. The current encodings are:

- x86_64 uses PAT indices. Normal uses index 0, which must contain write-back when PAT is available. Initialization rejects another type at that index. Device requires PAT support and UC at index 3. Write combining uses an existing WC entry or installs WC at index 1 with caches disabled and `WBINVD` around the PAT write.
- AArch64 copies the normal attribute and shareability fields from the existing mapping of `hal_paging_init()`. Device requires MAIR index 2 to contain Device-nGnRnE. Write combining selects the first MAIR entry containing Normal Non-cacheable or Device-GRE. Device and write-combining leaves clear the copied shareability field.
- RISC-V uses Svpbmt IO for device and NC for write combining when every enabled CPU advertises `svpbmt`. Normal has PBMT zero. Without Svpbmt, only normal memory is advertised because the base page-table format cannot enforce either nonnormal type.
- LoongArch maps normal to coherent cached, device to strongly ordered uncached, and write combining to weakly ordered uncached.

Executable paging operations do not themselves perform instruction-cache maintenance. Core calls `hal_cache_sync_executable_range_all_cpus()` before installing executable mappings in `map_present_run_locked()` and `map_fault_leaf_locked()`. `address_space_protect()` also synchronizes every present backing span before adding execute access. These paths are in `core/memory/address_space.c`. Paging operations do not otherwise clean or invalidate data caches. See [faults and address transfer](../../core/memory/faults-and-transfers.md).

## Query reconstruction

Each query walk stops at the containing leaf and combines the leaf-aligned physical field with the virtual offset. It then reconstructs common flags and a memory type from the native descriptor. This is a description of the native entry, not the core Mapping record.

Memory-type reconstruction is lossy for encodings the HAL did not create. For example, x86_64 reports any nonzero PAT index other than the selected WC index as device. AArch64 reports attributes other than its WC and device selections as normal. Callers should not use query results to classify arbitrary firmware mappings beyond these implemented encodings.
