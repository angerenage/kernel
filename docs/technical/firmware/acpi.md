# ACPI roots and tables

The common ACPI parser in `firmware/acpi/acpi.c` validates the root description and offers signature-based table iteration. It does not interpret controller records or evaluate AML. Public declarations are in `include/firmware/acpi.h`.

## Root initialization

`acpi_init()` performs these steps:

1. Verify that the supplied pointer is the direct-map address of an accepted physical span.
2. Validate the `RSD PTR ` signature and the 20-byte ACPI 1.0 checksum.
3. For revision 2 or later, validate a length from 36 through 4096 bytes and its extended checksum.
4. Select the XSDT when its address is nonzero. Otherwise select the RSDT.
5. Validate the selected SDT header, length, physical span, checksum, and root entry alignment.
6. Validate the header, complete physical span, length, and checksum of every nonzero root child.
7. Search the first FADT for a DSDT reference.
8. Publish the immutable root state. A single atomic owner performs these steps when first calls overlap.

The maximum accepted SDT length is 16 MiB. Packed length and address fields are copied before use, which avoids unaligned native loads.

An advertised nonzero XSDT that fails validation causes initialization to fail. The parser does not fall back to the RSDT. DSDT lookup differs. A missing or invalid DSDT leaves the stored DSDT pointer null but does not invalidate the ACPI root.

## Table iteration

`acpi_table_next(signature, cursor)` scans root entries beginning at the caller-owned cursor. A returned table advances the cursor to the following root index. Exhaustion sets it to the root entry count. Duplicate entries remain visible, including entries that contain the same physical address.

Every root child has already passed common SDT validation before the root is published. Iteration checks the requested signature and returns matching children without allowing signature filtering to bypass validation. A malformed child makes initialization fail even when no later query would request its signature.

The API refuses `RSDT` and `XSDT` lookups. A null cursor starts a scan at the first root entry and discards the continuation position. A null signature, unavailable ACPI state, or forbidden signature returns null without advancing a supplied cursor.

Returned pointers address complete, borrowed SDTs in the direct map. After physical-memory initialization, the firmware layer retains the pages containing the root, every root child, and the selected DSDT with fixed physical backing claims. Table-specific HAL decoders remain responsible for validating record lengths, offsets, identifiers, and hardware addresses inside a valid outer table.

## FADT and DSDT selection

The first valid FADT is used. When the table is long enough to contain `X_DSDT` and that field is nonzero, it is preferred. Otherwise the legacy 32-bit DSDT field is used. An invalid nonzero extended address is not retried through the legacy field.

The selected DSDT must pass normal SDT validation with the `DSDT` signature. It is retained separately because the DSDT is referenced by the FADT rather than listed in the root. `acpi_dsdt()` returns this pointer or null.

## Limits and tests

The common parser does not verify that every table address is unique, validate AML, or build a namespace. It also does not cache signature indexes, so repeated iteration rescans root entries.

`test/acpi_test.c` covers RSDP versions and checksums, XSDT and RSDT selection, physical gaps and memory types, complete child-table validation, signature filtering, duplicate entries, DSDT selection, retries after failure, concurrent first initialization, and publication behavior. HAL table decoder coverage is architecture-specific.

See [Capability views and uACPI](capabilities.md) for the sanitized userspace interface and [HAL consumers](consumers.md) for table-specific decoding.
