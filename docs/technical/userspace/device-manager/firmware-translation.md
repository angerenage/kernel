# Firmware descriptions to device records

The selected parser translates firmware data into device-manager builders. The manager does not read ACPI or Device Tree data itself. Both parsers use `userspace/programs/device_manager/lib/device.c` and publish every firmware device as an independent root.

## Device Tree translation

`dt_parser_parse()` in `userspace/programs/dt_parser/src/parser.c` walks the provider tree in depth-first order. A node is considered only when its own `status` and every ancestor's status are absent, `ok`, or `okay`. An enabled node without a valid `compatible` string list is skipped.

`submit_node()` translates one accepted node:

1. Prefix each compatible string with `dt:` while preserving firmware order.
2. Copy the node name when it is valid UTF-8 and fits the device-name limit.
3. Decode `reg` through the parent cell widths and every intervening `ranges` mapping, then claim the translated physical intervals as MMIO resources.
4. Resolve `iommus`, `interrupts`, or `interrupts-extended` through firmware phandles and claim the resulting DMA and interrupt sources.
5. Convert the remaining properties and commit the builder.

`reg-names` and `interrupt-names` are normalized to lower-snake-case resource names. Missing name lists produce `registers`, `dma`, or `interrupt`, with numeric suffixes when there is more than one resource. Overlapping names or more than 64 combined resources cause the node to be skipped.

Property conversion is implemented in `userspace/programs/dt_parser/src/property.c`. Names are lowercased and nonalphanumeric runs become underscores. A leading digit gains a `dt_` prefix. Empty values become true booleans, valid NUL-terminated strings become a string or string array, and other values remain opaque bytes. Properties already translated into compatibles or resources are omitted. A name that cannot be normalized is omitted. Two source names that normalize to the same name cause the whole device to be skipped.

Expected malformed node data normally returns `BAD_ARGUMENT` or `UNAVAILABLE` from `submit_node()` and skips that node. Allocation failures and provider transport failures stop traversal and abort the complete firmware root transaction, including devices committed earlier in the walk.

## ACPI translation

`acpi_parser_parse()` in `userspace/programs/acpi_parser/src/parser.c` first initializes uACPI from the provider's DSDT and SSDTs. `discover_device()` in `aml.c` traverses the namespace, skips aliases, evaluates `_STA`, and stages present devices.

An AML device receives compatible IDs in this order:

1. `acpi:` plus `_HID`, when valid
2. each valid `acpi:` plus `_CID`
3. the generic `acpi:device`

The absolute namespace path becomes both the diagnostic name and `acpi_path`. The parser also records available `acpi_hid`, `acpi_uid`, `acpi_status`, and `acpi_address` values. `_CRS` consumer memory, I/O, and exclusive interrupt resources are staged as numbered resources by `resource.c`.

The table-specific parsers add PCI ECAM data from MCFG, TPM properties from TPM2, and an x86 i8042 fallback from FADT. A provider or allocation failure in one of these passes aborts the complete firmware root transaction so partially enriched builders cannot be committed. Resource publication logs and skips individual claims that fail.

After staging, `acpi_device_set_commit()` commits devices in list order. A builder failure stops the loop and the manager removes earlier commits through the root transaction. The parser receives memory, interrupt, and optional x86 I/O-port authority. It does not receive DMA authority because no ACPI namespace-to-requester translation is implemented.

## Topology and lifetime boundary

Firmware parentage is not copied into `struct dm_device`. Device Tree nodes and ACPI namespace objects all become roots, including entries whose firmware parent was not emitted. The firmware capability is dropped when the parser finishes. Committed records contain copied names, compatible IDs, and property values plus claimed resource capabilities, so they do not borrow firmware pointers.

The [startup path](startup-and-firmware.md) explains how parser capability lifetime closes root discovery. The [device model](device-model-and-construction.md) covers the builder transaction and the separate parent-child links created later by drivers.

`userspace/programs/device_manager/test/state.c` covers complete root-set rollback and rejects rollback after child construction has begun. Provider and parser binaries are built for every architecture. There are no hosted end-to-end ACPI or Device Tree translation fixtures, so table and property conversion still rely on provider tests and boot integration.
