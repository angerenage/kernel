# Userspace device manager and driver supervision

The device manager owns an in-memory device forest, immutable device metadata, retained resource capabilities, a driver catalog, and the processes bound to devices. Firmware parsers create root devices. Bound drivers can create and remove descendants through their active device capability.

The manager advertises only its catalog-control service in the registry. Device and builder capabilities are private userspace-provider objects on the manager's channel. They are granted directly to parsers and selected driver processes.

The construction and device protocols are declared in `userspace/programs/device_manager/include/protocol/device.h`. Startup capability positions are in `protocol/device_manager.h` beside it. The registry-facing catalog-control protocol is `userspace/include/protocol/device_manager_control.h`.

## Implementation map

- [Startup and firmware discovery](startup-and-firmware.md) covers init integration, required services and kernel resources, source selection, parser launch, and root-discovery completion.
- [Firmware descriptions to device records](firmware-translation.md) covers Device Tree and ACPI traversal, identities, properties, resources, skipped input, and topology loss.
- [Device model and construction](device-model-and-construction.md) describes device identity, metadata, builders, parent links, commit, and rollback.
- [Resources and access control](resources-and-access.md) covers retained capabilities, resource claims, device rights, child authorization, and resource acquisition.
- [Driver catalogs and matching](catalog-and-matching.md) covers YAML validation, boot and installed catalogs, matching precedence, replacement, and retained declarations.
- [Driver launch and supervision](driver-launch-and-supervision.md) follows process creation, capability arguments, monitoring, retry, fallback, and diagnostic streams.
- [Removal, concurrency, and tests](removal-concurrency-and-tests.md) covers subtree teardown, provider failure cleanup, serialization, limits, and test boundaries.

## Boundaries

Firmware table and tree traversal are implemented by the ACPI and Device Tree parser programs. Controller, DMA, interrupt, and memory operations remain in their HAL and core subsystems. The manager stores only the resulting device description and delegated resources.

See [firmware descriptions](../../firmware/descriptions.md), [capability and IPC](../../core/capability/index.md), [HAL interrupts](../../hal/interrupts/index.md), [HAL IOMMU](../../hal/iommu/index.md), and the [userspace registry](../registry/index.md) for those mechanisms.
