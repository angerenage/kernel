# Capability views and uACPI

Kernel providers convert trusted internal firmware views into bounded capability protocols. They do not expose borrowed firmware pointers. Device Tree phandle resolution can, however, return a physical MMIO register address as a HAL-supplied controller identifier. Returning that identifier does not itself grant access to the controller. Provider initialization is part of `kernel_capability_init()` after HAL consumers have declared which descriptions they own.

## ACPI capabilities

`kernel/src/capability/acpi.c` creates the provider only when `acpi_available()` is true. Absence is a successful no-op. The provider has call, read, manage, and delegate rights. Claimed table objects have call, read, and delegate rights.

The provider excludes FADT, DSDT, SSDT, PSDT, MSDM, SLIC, WPBT, IBFT, NBFT, and UEFI signatures from generic enumeration. It also excludes every signature returned by `hal_acpi_consumed_tables()`. The exclusion applies to all instances of a signature.

Generic count and claim operations enumerate only the remaining root entries. Claim requires manage authority. A successful claim creates a lifecycle kernel object keyed by the raw table pointer. A second claim of that pointer fails until every grant derived from the first object is gone. Duplicate root entries can therefore have separate indexes but cannot be held as independent objects at the same time.

If the response or initial grant cannot be created, the new object is destroyed. A table object with no grants is also destroyed. Reads return bounded table-body bytes and metadata, never the SDT header or address.

Special provider calls expose a sanitized FADT subset and the AML table list. The FADT response contains only the preferred profile, IAPC boot architecture, flags, and ARM boot architecture when those fields exist in the table revision and length. Missing fields are zero.

The AML list contains the DSDT first and then valid SSDTs. If no valid DSDT was retained, the list is empty even when SSDTs exist. The information call returns revision and OEM metadata. The read call returns bounded table-body bytes.

## Device Tree capabilities

`kernel/src/capability/device_tree.c` obtains consumed-node reports from `hal_device_tree_consumed_nodes()`. It rejects invalid node identifiers, root consumption, invalid kinds, zero identifiers for typed resources, oversized specifiers, and conflicting typed reports. Duplicate unsupported reports are tolerated. When unsupported and typed reports name the same node, the typed report wins regardless of their order.

The provider removes every consumed node and its subtree from its public snapshot. Remaining nodes receive dense public identifiers beginning at one and public parent, child, and sibling links. Names and property values remain borrowed from the original blob, while calls return bounded copies.

A phandle request behaves according to the target:

- A visible node returns its public identifier and requires no specifier cells.
- A hidden unsupported node returns an unsupported result.
- A hidden interrupt or DMA controller returns a typed HAL controller identifier and required cell count. On supported platforms, its value is the controller register address supplied in the HAL consumption report.
- A request with the exact nonzero specifier invokes the HAL translator and returns an interrupt source with trigger and polarity, or a DMA source identifier.

This translation identifies a hardware source. It does not grant an interrupt or DMA resource. Those resources are obtained through their own providers.

Provider construction is transactional. Allocation or merge failure frees the temporary arrays and causes kernel capability initialization to fail.

## Userspace AML evaluation

The kernel does not run uACPI. `userspace/programs/acpi_parser/src/aml.c` reads the sanitized AML protocol in capability-sized chunks and supplies copied tables to the adapter in `third_party/uacpi/adapter/source/aml.c`.

The adapter initializes uACPI in hardware-reduced mode and executes the supplied DSDT, then SSDTs. DSDT failure is fatal to AML initialization. Individual SSDT failures are logged and skipped. `uacpi_kernel_get_rsdp()` is not implemented because uACPI receives tables through the capability protocol.

The parser publishes namespace devices and decoded resources. Provider or allocation failures while parsing MCFG, TPM2, or FADT abort the complete root transaction. Invalid optional table contents can still be ignored by the table-specific decoder. Namespace construction and resource staging failures also abort parsing. Failure to publish an individual staged resource is logged and skipped, then device publication continues.

Provider protocol tests are in `test/kernel_capability/acpi.c` and `test/kernel_capability/device_tree.c`. The general capability lifetime rules are documented in [kernel capability providers](../core/capability/kernel-providers.md).
