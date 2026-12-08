# Limine handoff

The Limine backend consists of the request records in `boot/limine/requests.c`, response conversion in `boot/limine/boot.c`, and the backend-neutral accessors in `boot/info.c`. The public records are defined in `include/boot/info.h`.

## Request records

`boot/limine/requests.c` targets Limine base revision 6. Start and end markers surround request records in dedicated linker sections. The backend requests:

- a memory map, HHDM offset, and executable physical and virtual bases
- the executable command line and boot modules
- a framebuffer, RSDP, and Device Tree blob
- multiprocessor information
- the TSC frequency on x86_64 only

All request revisions are zero. The linker retains the records with the `used` attribute. Limine fills their `response` pointers before entering `_start`.

## Validation and publication

`boot_init()` in `boot/info.c` calls `limine_boot_init()` unless a snapshot is already published. Initialization proceeds as follows:

1. `limine_protocol_supported()` checks the negotiated base revision.
2. `limine_boot_init()` requires a nonempty memory map, an HHDM response, and an executable-address response.
3. Every memory-map entry must be nonnull and the count must not exceed 256.
4. A present, nonempty module response must have an array of at most 64 entries. Every entry and module address must be nonnull.
5. The backend fills its static `boot_memmap`, `boot_modules`, and `limine_info` records.
6. `boot_info_publish()` publishes the snapshot only after conversion completes. It rejects a null or empty memory map and refuses a second publication.

Failure before step 6 leaves `boot_info_get()` null. `test/boot/state.c` verifies that an oversized module list does not expose a partial snapshot. It also verifies that a successful `boot_init()` is idempotent even if request responses are later cleared.

There is no rollback allocation because conversion uses fixed static storage. Partially written private arrays are overwritten on a later attempt and remain inaccessible until publication.

## Normalized memory map

Each Limine entry becomes `struct mem_range`. The conversion in `limine_mem_range_type()` preserves these distinctions:

| Limine type | Boot type |
| --- | --- |
| usable | `MEM_RANGE_USABLE` |
| reserved and reserved mapped | `MEM_RANGE_RESERVED` |
| ACPI reclaimable and ACPI NVS | `MEM_RANGE_ACPI` |
| bad memory | `MEM_RANGE_BAD_MEMORY` |
| bootloader reclaimable | `MEM_RANGE_BOOTLOADER_RECLAIMABLE` |
| executable and modules | `MEM_RANGE_KERNEL_AND_MODULES` |
| framebuffer | `MEM_RANGE_FRAMEBUFFER` |
| unknown | `MEM_RANGE_OTHER` |

Only `MEM_RANGE_USABLE` is passed to the PMM as allocatable by `kernel_init_memory()` in `kernel/src/init.c`. In particular, the current kernel does not reclaim bootloader-reclaimable or ACPI reclaimable ranges. See [physical memory management](../core/memory/physical-memory.md).

The base and length casts are not checked for truncation. All supported targets are 64-bit, but malformed lengths that do not fit `size_t` are not rejected independently.

## Optional records

An absent optional response produces an empty field rather than a boot failure.

The framebuffer path uses only entry zero. It requires a nonnull address and nonzero width, height, pitch, and bits per pixel. Pitch and height must fit `size_t`, and their product must not overflow. The stored address is the Limine-provided virtual address. The later kernel resource provider also requires the rounded mapping to belong exclusively to normalized framebuffer memory. Pixel mask fields are copied without validating that they agree with the bits per pixel.

The RSDP and DTB addresses are copied when nonnull. `firmware_init()` later validates each present source. It succeeds when both are absent, so controller discovery later in boot may still fail if a platform needs firmware data. See [firmware descriptions](../firmware/descriptions.md).

The x86_64 TSC frequency is copied when supplied. Other architectures leave `monotonic_counter_frequency_hz` zero.

## Modules and borrowed storage

Module descriptors copy `path`, `string`, `address`, size, and media type from each `struct limine_file`. The byte contents and both strings remain in Limine-owned storage. `boot_module_find()` matches either the module string or the basename of its path. It accepts `/` and `\` as path separators.

The fixed descriptor arrays and `struct boot_info` live for the kernel lifetime. The borrowed pointers remain usable in the current implementation because no boot-memory reclamation path exists. The boot API does not retain module contents with a memory-object reference.

`test/boot/state.c` covers required fields, ACPI memory-type normalization, optional firmware roots, framebuffer publication, coherent publication, and idempotence. It does not cover malformed framebuffer masks, pointer lifetime, or the real Limine request scanner.

CPU records are covered separately in [CPU discovery and startup](cpu-startup.md). Image contents are described in [image construction and command line](image-and-command-line.md).
