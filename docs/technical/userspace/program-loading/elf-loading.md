# ELF preparation and address spaces

The userspace loader reads executables through the raw filesystem file protocol. `elf64_image_parse()` in `userspace/programs/loader/src/elf64.c` validates the file. `loader_prepare_program()` in `load.c` creates the process, builds mappings, and installs runtime authority.

## Accepted executable format

The parser accepts little-endian ELF64 `ET_EXEC` files for the build architecture. Machine IDs match the kernel loader for x86_64, AArch64, RISC-V, and LoongArch.

It requires exact ELF and program-header structure sizes, at least one program header, a complete program-header table, and at least one `PT_LOAD`. `PT_INTERP`, `PT_DYNAMIC`, and `PT_TLS` make the image unsupported. Other program-header types are ignored.

Each load segment must have:

- `filesz <= memsz`
- a file interval inside the reported file size
- a nonoverflowing virtual interval
- power-of-two alignment when alignment exceeds one
- matching virtual-address and file-offset residues for that alignment

The entry must lie inside a nonempty executable segment. Sections are not read. There is no interpreter, relocation, dynamic linking, TLS image, position-independent executable, or auxiliary-vector support.

Malformed images return bad argument at the protocol boundary. Explicitly unsupported formats return unavailable. Filesystem I/O and allocation failures collapse to failed.

## Page layout planning

`loader_elf_plan_create()` in `load_plan.c` rejects logically overlapping nonempty segments. It rounds segment intervals to the process mapping granule, sorts their boundaries, and produces:

- contiguous `loader_elf_load_region` allocations across covered pages
- uniform-permission `loader_elf_load_run` mappings within each region

Gaps with no rounded segment coverage split regions. Consecutive runs with the same access are coalesced. If page rounding would combine writable and executable access in one interval, planning rejects the image before any region is loaded.

## Preparing one process

`loader_prepare_program()` performs:

1. Parse the ELF file and allocate loader state.
2. Create a `NEW` process with `process_create()`.
3. Query its PID and minimum mapping size.
4. Build the normalized load plan and recheck the entry.
5. Load every region.
6. Allocate an automatically placed initial heap.
7. Delegate restricted registry and allocator grants to the process.
8. Transfer mapping capabilities to the process.
9. Drop the loader's AddressSpace capability.

The prepared process does not run and has no process capability outside the loader. Its PID is returned so the protocol client can target startup capability grants before `RUN`.

## Loading a region

`load_region()` allocates one zeroed Memory object for a region and maps it read-write into the loader process. `populate_region()` reads each segment's file bytes directly into its offset within that region. Unwritten bytes, including BSS and page padding, remain zero.

The temporary mapping is removed before target mappings are created. Each protection run maps either the complete Memory or a `memory_slice()` at the run's fixed virtual address. The loader records each returned Mapping capability in `struct loader_mapping_authority`.

If a later run fails, `loader_discard_program()` unmaps every recorded target Mapping and destroys the process. Memory materialized during a failed attempt is reclaimed through Mapping and process teardown.

## Runtime grants and mapping ownership

`delegate_runtime_caps()` gives the prepared process:

- a peer registry grant with `CAP_CALL`
- a memory-allocator grant with call, read, and allocate rights

Peer delegation makes the child's registry grant independent of the loader grant. Restarting the loader does not revoke registry authority already held by running programs.

`transfer_mappings()` queries each Mapping's effective access, delegates a peer Mapping grant to the process, then drops the loader's grant. Rights reflect mapping access plus map, destroy, call, and delegate authority. Once preparation succeeds, the new process owns the Mapping capabilities while the loader retains only its process-control capability and prepared-state metadata.

The initial heap uses `HEAP_DEFAULT_GROW_SIZE` rounded to the process granule. It is anonymous read-write Memory with automatic virtual placement.

## Destruction

`loader_discard_program()` revokes the load grant, unmaps mappings still retained by the loader, kills and waits for the process, drops process control, and frees metadata. After mapping transfer, process destruction reclaims grants already targeted at the new process.

On successful `RUN`, `loader_release_program()` only drops the loader's process grant and frees metadata. The caller's delegated process grant and the process-owned Mapping grants remain.

Continue with [loader lifecycle failures](concurrency-failures-and-tests.md) or [init launch paths](init-launch-paths.md).
