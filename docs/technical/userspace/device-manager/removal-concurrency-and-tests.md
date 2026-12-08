# Device removal, concurrency, and tests

The manager uses one channel server thread for public device calls, builders, catalog control, private monitor events, and captured driver output. Worker threads wait, sleep, or send private calls. They do not mutate device or binding state directly, so manager lists require no locks.

The channel serializes concurrent clients with the common 16-request queue. Long operations still block the whole manager. Catalog loading performs synchronous file I/O, and reconciliation can synchronously call the registry, VFS, loader, and process startup paths for several devices.

## Explicit child removal

`DEVICE_OBJECT_OP_REMOVE_CHILD` is asynchronous teardown initiated by the currently running parent driver. The request names one direct child created by the same binding generation.

`dm_supervisor_remove_child()` performs these transitions:

1. Set the subtree root's `removing` flag.
2. Unpublish and abort builders whose parents lie in the subtree.
3. Move running or starting bindings in the subtree to `DM_DRIVER_STOPPING` and request process termination.
4. Invalidate generations and stop nonrunning bindings.
5. Wait for monitor events from active processes.
6. Unpublish every device object in leaf-to-root order.
7. Remove subtree bindings, free immutable metadata, and drop retained resource grants only after every required object has been unpublished.

New child operations are denied when any ancestor is removing. Metadata reads and resource acquisition remain available until final unpublication. Root devices have no public removal operation.

Provider failure uses a related path. Children created by the failed binding generation and all of their descendants are removed before retry or fallback. Other children of the same parent are preserved.

Unpublication is a two-phase state transition. A successful object withdrawal is remembered in the retained device record. If a later withdrawal fails, all device and binding records remain allocated and the failure is reported. A later attempt skips objects already withdrawn. This prevents published routing objects and binding pointers from referring to released state.

## Cleanup and rollback

- Builder publication failure aborts the new builder.
- Builder-begin reply failure unpublishes and aborts it.
- Device publication or commit-reply failure rolls back the newly committed leaf.
- Resource-acquisition reply failure revokes the new resource grant.
- Failed catalog parsing leaves the active catalog unchanged.
- Catalog reply failure does not undo activation.
- Builder mutation reply failure does not undo the mutation.
- Removal reply failure does not cancel scheduled teardown.

`device_server_deinit()` withdraws the control service, requests termination of every live driver with a bounded retry count, and waits for each successful request before freeing bindings. It then unpublishes manager objects, drops device resources and root capabilities, destroys the channel, and releases active and retired catalogs. Failures are printed and remaining processes are covered by the manager's kernel guardian relationship.

Resources already delegated from a device and service capabilities published by a driver can also outlive the manager's device record. Their lifetime follows their own capability objects rather than the manager's topology entry.

## Limits and incomplete behavior

- Device and builder IDs stop before `1 << 62` and are not reused during one manager lifetime.
- Each builder retains at most 1 MiB, 64 compatible IDs, 1024 properties, and 64 resources.
- Driver and catalog counts have no explicit quotas.
- Every catalog generation is retained until manager shutdown.
- A device with no matching driver has no binding record until a catalog eventually matches it.
- The manager exposes no device enumeration, binding status, log retrieval, or manual rebind protocol.

## Test coverage

`userspace/programs/device_manager/test/state.c` is declared by the device manager as the `device_manager_state` hosted test. It exercises root transaction rollback, child-topology rejection, transactional combined properties, child-name uniqueness, exact delegated resource validation, and partial subtree unpublication failure. The partial-failure case verifies that device records remain linked until a retry withdraws the remaining object.

The executable is also compiled as part of the userspace build. `test/capability/delegation.c` and `test/ipc/capability_queue.c` cover the underlying grant and channel behavior. `test/kernel_capability/device_tree.c`, `test/dt_test.c`, and `test/acpi_test.c` cover firmware providers and validation rather than userspace parser translation.

Missing coverage includes zero-grants cleanup, catalog precedence, replacement with live bindings, process-exit ordering, retry timing, fallback, full server dispatch, reply cancellation, and guardian activation during manager failure.
