# Device-manager startup and firmware discovery

Init supervises the device manager as an essential userspace process. The manager cannot start until the loader and VFS services are available through the registry.

## Launch from init

`device_manager_launch()` in `userspace/programs/init/src/device_manager.c` performs these steps:

1. Acquire the `elf64` loader and root VFS services.
2. Open `/boot/device_manager.elf` with `CAP_READ | CAP_DELEGATE`.
3. Ask the loader to prepare a process named `device-manager`.
4. Acquire optional ACPI, Device Tree, DMA, and x86 I/O-port kernel resources, plus the required interrupt root.
5. Pass the physical-memory allocator, firmware providers, hardware roots, kernel command-line arguments, and standard output streams through `program_run()`.
6. Retain the process capability in init and spawn a monitor thread through `process_finish_launch()` in `userspace/programs/init/src/supervisor.c`.

Standard input is absent. Standard output and error use the terminal service when available, with init's serial stream as fallback. The manager requires a memory allocator and interrupt root. DMA, ACPI, Device Tree, and x86 I/O ports may be absent.

The loader separately installs the registry grant and heap memory allocator in `struct process_startup_info`. The physical-memory allocator in the manager's application capability vector is broader hardware-discovery authority. It is not the allocator used implicitly by the C heap.

An unavailable loader or VFS leaves the manager stopped until registry activity causes init to retry. A manager restart reconstructs all device and binding state from scratch. Each launched driver has the manager installed as its kernel guardian, so manager teardown terminates drivers before the replacement instance reconstructs the topology.

## Source selection

`device_manager_source_select()` in `userspace/programs/device_manager/src/source.c` parses at most one `device_manager.source=` command-line option.

- `dt` requires a Device Tree capability whose root query succeeds and returns a nonzero valid node.
- `acpi` requires only a noninvalid ACPI capability.
- `auto`, or no option, prefers a valid Device Tree and otherwise selects a noninvalid ACPI capability.

A missing value, duplicate option, unknown value, or unavailable explicitly selected source makes startup fail. ACPI selection does not probe the provider before launch, unlike Device Tree selection.

The unused firmware capability is dropped. `main()` in `userspace/programs/device_manager/src/main.c` then initializes the server, loads the boot catalog, advertises the control service, and launches exactly one parser.

## Parser launch and authority

`device_manager_parser_launch()` in `userspace/programs/device_manager/src/bootstrap.c` opens either `/boot/dt_parser.elf` or `/boot/acpi_parser.elf` and starts it as a detached process.

The parser receives:

- the selected firmware provider with read rights, plus `CAP_MANAGE` for ACPI
- the private root-construction capability with `CAP_CALL | CAP_MANAGE`
- memory-allocation authority sufficient to inspect and claim MMIO ranges
- optional DMA authority for resolving and claiming Device Tree firmware sources
- interrupt authority for resolving and claiming fixed sources
- x86 I/O-port derivation authority for the ACPI parser when available

The manager retains its original memory, DMA, interrupt, and I/O-port roots for later driver grants. DMA authority is passed only to the Device Tree parser because the ACPI parser does not translate namespace devices into DMA requester identities. After a successful start the manager drops its firmware grant and its own grant to the root-construction object.

## Root completion

The root-construction object is published with zero-grants lifecycle events. Each builder is a separate object. After every traversal, staging, resource, and builder operation succeeds, the parser explicitly commits the complete root transaction. When its last root grant disappears, `device_server_handle_event()` calls `cap_unpublish_if_unused()` for `DEVICE_ROOT_OBJECT_ID` and closes root construction.

Root devices committed while the root object is still published are not matched immediately. A committed root transaction is then reported and passed to `dm_supervisor_reconcile()`. If the parser reports failure, exits, or loses its grants without committing the root transaction, the manager unpublishes all builders and root device objects, releases their resources, reports the failure, and exits unsuccessfully. Init then applies its normal supervised restart policy. Driver-created children are matched as soon as their commit reply succeeds.

Capability lifetime still determines when root construction is closed, while the explicit transaction state determines whether the discovered set survives. There is no retry of another firmware source and no parser restart inside one manager generation.

Both current parsers submit firmware-derived devices as manager roots. Device Tree traversal order and ACPI namespace relationships are not reproduced as device parent links. Parent-child links begin when a bound driver declares a child through a committed device capability.
