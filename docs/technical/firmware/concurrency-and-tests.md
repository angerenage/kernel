# Failure, concurrency, and test boundaries

The firmware parsers use immutable publication rather than mutable caches. Their consumers still have format-specific failure and ownership rules.

## Concurrency invariants

- Parser state is fully written before the release store that publishes availability.
- Readers perform an acquire load before using retained state.
- Published state and capability snapshot arrays are immutable.
- ACPI iteration cursors belong to callers and are not shared parser state.
- Device Tree nodes are offsets into immutable structure data.
- Raw tables and properties remain borrowed and must never be modified or freed.
- Fixed physical backing claims retain every page containing a published table or blob.

These rules make concurrent lookup lock-free after initialization. Atomic first-initializer states serialize ACPI and Device Tree validation without placing a lock in lookup paths. Failed initialization returns the state to retryable, while successful initialization is final. The normal boot sequence still completes firmware initialization on the bootstrap CPU before application processors start.

The ACPI capability registry serializes object creation and grant lifetimes for exclusive table claims. Device Tree public identifiers and consumed-node arrays are constructed once before provider publication, then read without mutation.

## Failure boundaries

A malformed RSDP, selected root table, root-listed SDT, FDT header, or FDT structure is a fatal boot initialization error when that description was supplied. ACPI child validation occurs before signature filtering and publication. Absence of a description is not an error.

A bad DSDT prevents AML exposure but does not invalidate an otherwise valid root because the DSDT is referenced through the FADT rather than listed as a root child. Device Tree structural validation is whole-blob validation, while device-specific schema failures are reported by the individual lookup or HAL consumer. Device register translation validates the complete interval at every traversed bus, and PCI IOMMU routing accepts only enabled controller nodes.

HAL decoder failure is consumer-specific. Some discovery routines reject the complete input. Others retain valid records parsed before a malformed later record. Controller chapters document those paths rather than the common firmware layer imposing a common rollback policy.

Capability-provider absence is a successful no-op. Allocation failure, conflicting HAL consumption reports, or inability to create required provider objects fails `kernel_capability_init()` and therefore kernel startup. Claim and response failures roll back newly created ACPI table objects.

## Implementation limits

- Device Tree traversal and phandle lookup can be quadratic because no indexes are built.

## Test coverage

`test/acpi_test.c` and `test/dt_test.c` exercise the common parsers with valid, truncated, misaligned, overlapping, duplicated, and otherwise malformed data. They also force concurrent first calls and verify that only one validation path runs. `test/firmware_storage_test.c` covers merged physical retention claims, repeat retention, rollback, and retry. `test/kernel_capability/acpi.c` and `test/kernel_capability/device_tree.c` cover filtering, bounded reads, claims, public topology, phandle translation, and provider rollback.

Platform tests and in-kernel selftests cover selected controller decoders and HAL integration. There is no single end-to-end test that starts from a firmware blob and validates every userspace-discovered device across all four architectures. Hardware programming paths also depend on platform-specific tests and real-machine validation.

See [Build and test implementation](../build-and-tests.md) for how native tests and selftests are selected.
