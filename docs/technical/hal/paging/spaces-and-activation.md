# Paging spaces and activation

`struct hal_paging_space` is private to each platform file. Every backend stores root physical addresses, a PMM address for the record itself, an active CPU bitmap, and small architecture state. x86_64 and RISC-V also link process spaces into a registry used for shared kernel-root propagation.

## Global initialization

`address_space_init()` in `core/memory/address_space.c` calls `hal_paging_init()`, obtains `hal_paging_kernel_space()`, and wraps it in the core kernel address space. The backend does not build a replacement kernel hierarchy. It captures the roots already installed by boot firmware and the boot protocol.

Initialization on every backend checks that:

- the PMM allocation granule is nonzero
- 4 KiB is an exact multiple of the PMM granule
- one paging-space record fits in a PMM granule
- an overflow transaction page can hold at least one record

The architecture checks then validate the active translation format and build the address mask and leaf-size report. x86_64 also enables `CR0.WP`, requires active NX support, enables PGE when possible, and prepares PAT state. LoongArch installs its page-walk geometry and enables paged coherent access in `CRMD`.

`kernel_cpu_boot_bind_current()` in `kernel/src/boot/cpu_boot.c` calls `hal_paging_init_local()` when each CPU is bound. Every backend records the kernel space as that CPU's initial active root. x86_64 also installs the selected WC PAT entry on the CPU.

## Process space creation

`hal_paging_space_create()` allocates one PMM granule for the private record and one aligned 4 KiB root. Allocation of the second object frees the first on failure. Further setup is performed while holding `paging_lock`.

The kernel half is attached differently:

- x86_64 and RISC-V copy root entries 256 through 511 from the kernel root. Existing child hierarchies are shared. Lower root entries remain zero. Later kernel mutations mirror affected upper root entries into every registered process root before synchronization completes.
- AArch64 creates a new lower root and stores the kernel `TTBR1_EL1` root as the upper root.
- LoongArch creates a new lower root and stores the kernel `PGDH` root as the upper root.

The new space therefore owns its lower root and all tables later allocated beneath it. It does not own shared kernel tables.

For x86_64 and RISC-V, changes below an already copied upper entry are visible through shared child tables. Mirroring the root entry also covers the first hierarchy allocation in a previously empty upper region and removal of an empty root child.

## Activation

`address_space_activate()` delegates to `hal_paging_activate()`. Scheduler dispatch invokes this for the selected process address space. See [scheduling and preemption](../../core/execution/scheduling.md).

Activation is serialized with page-table changes. Every backend removes the current CPU from its previous space bitmap and adds it to the new space before installing the hardware roots:

1. x86_64 writes the root to CR3. All spaces use PCID zero. The CR3 write flushes nonglobal translations.
2. AArch64 writes both TTBR0 and TTBR1, with an ISB after each write, then issues a complete inner-shareable EL1 invalidation.
3. RISC-V writes the preserved mode and ASID prefix plus the new PPN to `satp`, then executes `sfence.vma x0, x0`. All spaces retain the same ASID bits captured at initialization.
4. LoongArch writes PGDL and PGDH, executes page-table and instruction barriers, then invalidates the complete local TLB.

The x86_64 shootdown implementation uses the active bitmap to narrow process-space invalidation. The other shootdown implementations still target all online CPUs or use an architectural broadcast, but retain the bitmap to protect hierarchy lifetime.

## Destruction

`hal_paging_space_destroy()` rejects null records, the captured kernel root, and any space with a nonempty active CPU bitmap. It recursively frees lower-hierarchy table pages, frees the lower root, clears the record, then frees the PMM granule containing the record. Callers receive failure without mutation when the space is still active.

x86_64 and RISC-V recurse only through root entries 0 through 255 to avoid freeing shared kernel tables. AArch64 and LoongArch own separate lower roots, so they traverse the complete lower hierarchy. Mapped physical data pages are never freed here.

`address_space_destroy_process()` detaches core mappings and directly destroys nonkernel HAL state.

Hierarchy, root, and paging-space record releases use the common checked paging release policy. PMM rejection is fatal because destruction cannot restore the already detached hierarchy or safely transfer its ownership elsewhere.
