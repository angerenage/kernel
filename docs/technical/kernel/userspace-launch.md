# Initial userspace launch

`kernel_launch_init_process()` in `kernel/src/init.c` turns the `init.elf` boot module into the first process. `kernel_elf_load_process()` in `kernel/src/elf_loader.c` is also used by the userspace loader capability for later boot modules.

## ELF acceptance

The loader copies headers with `memcpy`, so misaligned module storage is not accessed through misaligned typed pointers. It accepts only ELF64, little-endian, current-version `ET_EXEC` images for the configured machine:

| Architecture | ELF machine |
| --- | --- |
| x86_64 | 62 |
| AArch64 | 183 |
| RISC-V | 243 |
| LoongArch | 258 |

The ELF header and program-header entry sizes must exactly match the private loader structures. There must be at least one program header and its complete table must fit within the module. Section headers are ignored.

Only `PT_LOAD` records affect the process. Each must have `filesz <= memsz`, a file range within the module, and a nonoverflowing virtual range. Zero-sized segments are accepted but do not create a mapping. At least one `PT_LOAD` record must be seen.

The loader supports alignment values 0, 1, or exactly the address-space minimum mapping size. It also requires file offset and virtual address to have the same offset within that granule. Larger ELF alignment requests return `KERNEL_ELF_LOAD_UNSUPPORTED` even if the address happens to satisfy them.

## Segment materialization

For each nonempty load segment, `kernel_elf_load_segment()` performs:

1. Round the segment virtual range outward to minimum mapping granules.
2. Create zeroed anonymous memory for the full rounded range.
3. Map it at the fixed virtual base with final permissions plus temporary read and write access.
4. Copy `filesz` bytes from the boot module with `address_space_copy_to()`.
5. Apply the final ELF read, write, and execute permissions.
6. Publish a mapping capability whose read, write, and execute rights match those final permissions.

Anonymous backing leaves BSS and page padding zeroed. `test/elf_loader/segments.c` verifies copied bytes, BSS, independent text and data permissions, matching mapping authority including execute-only segments, page-padding sanitization, and initial-heap sanitization.

The loader does not preflight the complete layout. Overlapping `PT_LOAD` ranges are left for `address_space_map()` to reject after earlier segments have been created. On any segment, entry validation, or heap failure, `process_destroy()` tears down the partial process and its published mapping capabilities. `test/elf_loader/rollback.c` checks process, page-table, and PMM cleanup for invalid entry and missing-load failures.

After all segments, the entry byte must validate as userspace executable memory. The loader then creates an automatically placed, read-write anonymous heap of `HEAP_DEFAULT_GROW_SIZE`, rounded to the mapping granule, and publishes its mapping capability. It does not load an interpreter, apply relocations, process TLS, or support position-independent executables.

## Initial grants

After ELF loading, the kernel grants the process:

- the aggregate kernel-resources capability with call, read, and delegate rights
- the root memory-allocator capability

Failure of either grant destroys the process. Process destruction is responsible for removing a grant that succeeded before a later step failed.

The aggregate provider in `kernel/src/capability/kernel_resource.c` lists and grants only providers currently available. These can include boot modules, serial, loader, framebuffer, DMA, interrupts, ACPI, Device Tree, and x86 I/O ports. The init process does not receive every resource capability eagerly.

The boot-module provider in `kernel/src/capability/boot_module.c` continues to use the borrowed Limine bytes. Direct reads copy from the stored virtual address. On the first map, it subtracts `mm_info.direct_map_offset`, rounds the physical range to the CPU mapping granule, and caches one physical `struct memory` per module under `boot_module_memory_lock`. Each caller receives a separate read-only mapping plus the data offset within the rounded range. `test/kernel_capability/module.c` verifies shared physical backing, resolution rollback, enumeration validation, direct lookup, and zero-length reads.

See [kernel capability providers](../core/capability/kernel-providers.md) for provider call and lifetime behavior.

## Startup record and arguments

The kernel first asks `kernel_cmdline_userspace_arguments()` for the count and byte size of unrecognized tokens. Count must fit `uint32_t`, and the complete record must fit `THREAD_START_ARG_MAX_SIZE`.

It allocates one temporary `struct init_startup_info` followed by the consecutive NUL-terminated argument strings. The record contains:

- the record size and initial heap range
- the memory-allocator and kernel-resources capability IDs
- argument count, byte offset, and byte size

For zero arguments, the offset is zero. The temporary kernel allocation is freed immediately after `process_start_main_thread()` returns.

The thread parameters select entry `loaded.entry`, the default userspace stack size, no preferred CPU, and a non-detached thread named `init/main`. The userspace thread creation path in `core/threading/uthread.c` creates the user stack and copies the startup bytes into it with `address_space_copy_to()`. The user entry receives the copied block, not the freed kernel buffer.

If thread start fails, `process_destroy()` reclaims the loaded process. On success the process and main thread remain registered and scheduler-owned. `kernel_main()` does not wait for init and enters the BSP idle scheduler.

`test/elf_loader/format.c`, `segments.c`, and `rollback.c` cover loader input, permissions, zeroing, and cleanup. `test/boot/cmdline.c` covers serialization. There is no native test that spans Limine module discovery, initial grants, `process_start_main_thread()`, and init entry as one flow.

Later boot-module and filesystem-backed launches are documented in [userspace program loading and supervision](../userspace/program-loading/index.md).
