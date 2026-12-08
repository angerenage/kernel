# Driver catalogs and matching

Driver catalog structures and parsing are implemented in `userspace/programs/device_manager/src/driver.c`. A catalog is an ordered linked list of `struct dm_driver` records.

## Catalog format

`dm_driver_catalog_load()` reads one strict YAML document with `format_version: 1` and a `drivers` mapping. Each driver declaration has:

- a unique lower-snake-case name
- one normalized absolute executable path
- a nonempty ordered list of unique UTF-8 compatible IDs
- an optional list of unique root capability names

Recognized root capabilities are `memory_allocator`, `dma`, `interrupts`, and `io_ports`. Unknown or duplicate mapping keys, capabilities, compatible IDs, or driver names reject the complete catalog. Extra YAML documents are rejected. Parsing builds a temporary catalog and exposes no partial state on failure.

The catalog has no explicit driver-count or compatible-count quota. Limits are available memory, YAML sizes, the 255-byte compatible-ID limit, the 63-byte driver-name limit, and the IPC-compatible executable-path bound.

## Boot and installed catalogs

At startup, `main()` loads `/boot/boot-drivers.yaml`, which is built from `userspace/config/boot_drivers.yaml`. It contains the storage path needed to discover and mount the configured root filesystem. Executables use `/boot` paths supplied by bootfs.

After configured mounts are ready, `update_driver_catalog()` in `userspace/programs/init/src/supervisor.c` obtains the manager control capability with `CAP_WRITE` through the registry and requests `/etc/drivers.yaml`. That file is built from `userspace/config/drivers.yaml`, uses installed `/bin` executables, and adds the non-boot input drivers.

The manager advertises ordinary control clients only `CAP_CALL | CAP_READ`. The registry retains `CAP_WRITE`, allowing init's privileged `registry_grant()` path to obtain `DEVICE_MANAGER_CONTROL_RIGHTS` for replacement.

`update_catalog()` loads the replacement before changing state. It allocates a retired-catalog node, moves the old catalog into it, installs the new catalog, increments `catalog_generation`, and calls `dm_supervisor_catalog_updated()`. Parse, allocation, or generation-overflow failure leaves the active catalog unchanged.

## Matching precedence

`match_driver()` implements two nested priority orders:

1. Iterate the device's compatible IDs in provider order.
2. For each ID, iterate driver declarations in catalog order.
3. Select the first nonrejected driver containing that exact ID anywhere in its own compatible list.

The order of compatible IDs inside a driver declaration does not affect matching. Duplicate claims across drivers are allowed and provide fallback order.

A newly committed device with no match remains without a binding. `dm_supervisor_reconcile()` revisits all unbound devices after firmware-root completion and catalog replacement.

## Replacement and retained declarations

Existing running, starting, backoff, and stopped bindings keep their current driver declaration after catalog replacement. Unsupported bindings and bindings quarantined by launch infrastructure are reconsidered against the new active catalog. A binding quarantined by failed device teardown retries that teardown before any new launch. Unbound devices are then reconciled.

Rejected drivers are compared by pointer or driver name during one catalog generation. Catalog replacement clears rejection history for unsupported and launch-quarantined bindings, allowing a corrected declaration with the same name to be selected again.

Every superseded catalog is retained in `device_server.retired_drivers` until manager shutdown because bindings and rejection arrays contain declaration pointers. Retired catalogs also retain cached executable capabilities. There is no reclamation pass after old bindings disappear, so repeated catalog replacement grows memory and capability use.

The new catalog is activated first, then `dm_supervisor_catalog_updated()` synchronously reconsiders recoverable bindings, retries quarantined teardown, and reconciles unbound devices. Only after that work returns does `update_catalog()` send its reply. Reconciliation may perform blocking registry, VFS, and loader calls on the manager's server thread, so a catalog update can delay its own response. A failed reply does not restore the previous catalog or undo driver launches initiated during reconciliation.
