# System configuration and namespace transition

Init reads the configuration selected at Meson configure time as `/boot/system.yaml` from the initial bootfs namespace. By default this is the tracked `userspace/config/system.yaml`, which selects the QWERTY keyboard layout. When the Git-ignored `userspace/config/system.local.yaml` exists, Meson uses it instead. `init_configuration_load()` in `userspace/programs/init/src/configuration.c` reads at most 1 MiB. After parsing the configuration document, it asks libyaml for the stream terminator. A second document is rejected even when it is empty.

`system.local.yaml` is intended for machine-specific settings. It must satisfy the same schema as the default configuration. Run `scripts/build.sh` after creating, changing, or removing it so Meson reconfigures the selected input.

## Accepted schema

The root must be a mapping with:

- required plain scalar `format_version: 1`
- required `text_input` mapping
- required `mounts` sequence containing the root transition

Unknown or duplicate keys are rejected. `text_input` must contain exactly one `keyboard_layout` absolute path shorter than 256 bytes.

Each mount has:

- exactly one `uuid` or `service` identity
- a required absolute `mount_point`
- optional `read_only` whose scalar text is `true` or `false`

Service identities accept ASCII letters, digits, underscore, hyphen, and period. UUID values use the same syntax and are normalized to lowercase. There are at most 16 mounts. Service identities and mount points must each be unique.

The mount list must contain exactly one `/` entry. A `/boot` entry is rejected because root pivot reserves that path for bootfs. Mount service identities and paths remain unique, so a second root entry is also rejected.

The boot option `text_input.layout=qwerty` or `text_input.layout=azerty` overrides the configured path with a built-in `/etc` path. A duplicate option, a value-less option, or any other value is fatal.

## File loading and cleanup

Init opens the configuration through VFS and requires a nonempty regular file. It reads until the reported size is complete. A zero-length intermediate read is an I/O failure.

YAML parser allocation errors are distinguished from malformed YAML and schema rejection. The output structure changes only after the complete first document and the next root-node check. Failure to drop the opened file capability converts an otherwise successful load into an I/O error.

There are no focused tests for this parser or schema.

## Configured mounts

`mount_configured_filesystems()` resolves raw filesystem services by the configured registry service name. It processes the root mount first, then all other mounts. If the root provider is absent, nonroot mounts do not proceed.

Init intersects configured write intent with the provider's advertised rights. A provider lacking `CAP_WRITE` is mounted read-only even when `read_only` is false. It delegates the selected raw root to the VFS owner before mounting.

An absent filesystem service returns a wait state. Other registry, delegation, or VFS errors are fatal. The `mounted[]` array prevents repeating mounts already completed in the current VFS generation.

Root replacement, the non-atomic namespace gap, grant consumption, and rollback are documented in [bootfs and root pivot](../vfs/bootfs-and-root-pivot.md).

## Driver catalog transition

After every configured mount is ready, init acquires device-manager control and requests catalog replacement from `/etc/drivers.yaml`. The device manager validates and commits the catalog. Only then does init start installed input and interactive programs.

If VFS restarts, init clears configured mount state and catalog activation, remounts bootfs as root, rebuilds configured mounts, and requests catalog activation again. If only the device manager restarts, mounted filesystems remain recorded but catalog activation is repeated.

The parsed system configuration is not reloaded after VFS, bootfs, or root-filesystem restart. Mount and text-input choices remain those read during the first successful startup pass.

The boot and installed catalog distinction is documented in [driver catalogs and matching](../device-manager/catalog-and-matching.md).

Continue with [supervision](supervision.md) or return to the [chapter index](index.md).
