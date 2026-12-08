# Device resources and access control

`struct dm_resource` stores a lower-snake-case name, a capability targeted at the manager process, and the maximum rights that a driver may acquire. The manager owns that grant until the device is removed or the manager exits.

## Resource transfer into a builder

`device_builder_add_resource()` in `userspace/programs/device_manager/lib/device.c` delegates `requested rights | CAP_DELEGATE` to the builder's authenticated manager PID. It sends the delegated capability ID and records only the requested driver-rights mask. Failure revokes the delegated child.

Before accepting the capability, the server asks the process provider to verify that the grant is live, targets the manager process, and carries exactly `requested rights | CAP_DELEGATE`. A malformed raw request therefore cannot record unrelated authority or claim rights that the retained grant lacks. The accepted grant becomes builder ownership and is dropped on abort.

The runtime has helpers for common firmware resources:

- `device_builder_add_mmio_resource()` claims an aligned physical range as device memory.
- `device_builder_add_dma_resource()` resolves and claims one IOMMU source.
- `device_builder_add_interrupt_resource()` resolves and claims one fixed interrupt with explicit trigger and polarity.

These helpers attach the claimed capability, then drop the parser's temporary grant. Hardware translation, ownership, and controller behavior are documented in the core memory, HAL IOMMU, and HAL interrupt chapters.

## Device capabilities

The manager retains each committed device capability with `DEVICE_CAP_DRIVER_RIGHTS`. A selected driver receives only:

`CAP_CALL | CAP_READ | CAP_MANAGE`

Read permits metadata and resource queries. Manage exposes child construction and removal operations. The driver grant lacks `CAP_DELEGATE`.

`device_server_grant()` can delegate another subset of `DEVICE_CAP_DRIVER_RIGHTS`, but no current call site or public manager operation exposes it. There is no registry enumeration of device objects. The selected driver is the only ordinary recipient in the current implementation.

## Resource acquisition

`DEVICE_OBJECT_OP_ACQUIRE_RESOURCE` requires `CAP_READ`, an exact resource name, and a nonzero rights subset of the stored maximum. `acquire_resource()` delegates that subset directly to the authenticated caller. If reply delivery fails, the new grant is revoked.

Removing a device drops the manager's resource grant but does not revoke capabilities already acquired from it. Capability drop reparents descendants. Existing resource handles can therefore outlive the device record, subject to the underlying kernel or userspace object's own lifetime rules.

## Child authorization

`CAP_MANAGE` is necessary but not sufficient for device-tree mutation. `dm_supervisor_authorize_child()` also requires:

- no ancestor is being removed
- the parent has a binding in `DM_DRIVER_RUNNING`
- the authenticated caller PID equals that binding's current process PID

The builder records the binding and generation. A committed child copies both into `provider_binding` and `provider_generation`. Removal requires the same current binding generation, which prevents a restarted driver from deleting a child created by an earlier generation before supervisor cleanup completes.

Root construction is different. Only the selected parser receives the private root capability. Root builders have no provider binding or generation.
