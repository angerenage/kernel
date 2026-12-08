# Initialization and retained storage

Firmware descriptions enter the kernel through the normalized `boot_info` structure. `firmware_init()` in `firmware/init.c` initializes every description that is present. It returns success when neither ACPI nor a Device Tree was supplied. Callers must use `acpi_available()` and `dt_available()` to test each provider separately.

## Boot ordering

`kernel_main()` in `kernel/src/init.c` follows this order:

1. The architecture entry code calls `kernel_main()`, which invokes `boot_init()` to validate and publish boot information.
2. `firmware_init()` validates the RSDP and DTB when their addresses are nonzero.
3. `hal_serial_init()` selects the serial console after firmware validation and before CPU topology setup.
4. CPU topology and physical-memory initialization follow.
5. `firmware_retain()` claims the physical pages that back every published ACPI table and the complete DTB.
6. Interrupt, timer, and IOMMU HAL backends consult published firmware descriptions during their respective initialization paths.
7. Kernel capability providers construct filtered userspace views after the heap and capability subsystem exist.

A failure from either present description aborts kernel initialization. A valid ACPI description does not hide a failed Device Tree initialization, or the reverse.

## Accepted physical memory

Both parsers require boot pointers to be direct-map addresses derived from physical addresses in the boot memory map. Their accepted range types differ.

- `acpi_physical_span()` in `firmware/acpi/acpi.c` accepts `MEM_RANGE_ACPI` and `MEM_RANGE_RESERVED` ranges.
- `dt_physical_span()` in `firmware/dt/dt.c` accepts only `MEM_RANGE_BOOTLOADER_RECLAIMABLE` ranges.

The span checks can cross adjacent accepted ranges. They reject arithmetic overflow, gaps, and a transition into any other range type. The DTB address must also be aligned to eight bytes.

After physical-memory initialization, the firmware layer rounds every retained span outward to the allocator granule, sorts and merges overlapping pages, and creates a fixed physical backing for each resulting extent. These backing objects remain owned by the firmware layer for the lifetime of the kernel. A claim failure rolls back every new backing and aborts boot, so firmware validity is never published as a promise of storage ownership by itself.

## Publication and pointer lifetime

ACPI retains the boot information pointer, the root table pointer and layout, and an optional DSDT pointer. Device Tree retains pointers to the blob, structure block, and strings block. Neither parser copies table or property contents.

Initialization fills this state and then publishes availability with a release atomic store. Readers use acquire loads. A compare-and-exchange state transition gives one caller ownership of first initialization while concurrent callers wait for success or retry after failure. After successful publication the state is immutable, so lookup does not require a lock.

Returned table pointers, node property pointers, and strings are borrowed views. Callers must not free or modify them.

## Reinitialization

A successful initializer becomes a no-op on later calls, including calls with different arguments. A failed attempt does not publish availability and may be retried. Concurrent first calls are serialized separately for ACPI and Device Tree. A waiter observes the completed publication or becomes the next initializer after a failed attempt.

See [ACPI roots and tables](acpi.md) and [Device Tree validation and traversal](device-tree.md) for format-specific validation.
