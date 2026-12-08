# Bootfs, configured mounts, and root pivot

Bootfs and FAT32 are raw filesystem providers. Init discovers their `fs/filesystem@1.0` services through the registry and delegates raw root-directory capabilities to the VFS. The VFS uses those supplied capabilities without performing registry discovery for each mount.

## Initial boot namespace

Init launches the VFS first, then launches `bootfs.elf` with the kernel module provider. Bootfs advertises service `boot` and exposes a read-only root containing one `boot` directory. That directory contains the boot modules as files.

The kernel-side module identities, lookup, read, and Mapping operations are documented in [boot modules](../../kernel/resources/boot-modules.md). Bootfs is an adapter over those capabilities. The VFS does not inspect boot-module storage.

`mount_bootfs()` in `userspace/programs/init/src/supervisor.c` delegates the bootfs root to the VFS with call, read, and delegate rights, then mounts it read-only at `/`. Programs can consequently open modules through paths such as `/boot/vfs.elf` while later bootstrap programs still use the kernel loader directly.

If bootfs restarts, init unmounts the old bootfs location and mounts the new provider grant. If the VFS restarts, init treats bootfs as the root again and reconstructs all configured mounts.

## Configured filesystems

`init_configuration_load()` reads `/boot/system.yaml` from the initial bootfs namespace. Each mount selects a raw filesystem registry service by explicit service name or normalized UUID. Configuration accepts at most 16 unique services and unique mount points. It rejects a configuration containing both `/` and `/boot`, because a root pivot reserves `/boot` for bootfs.

`mount_configured_filesystems()` processes the root entry first. If its provider is absent, all other configured mounts wait. A provider lacking advertised `CAP_WRITE` is mounted read-only even when configuration did not request it. Init records the provider PID for every active configured mount and rechecks those identities after filesystem registry changes.

If a configured service disappears or changes owner, init marks that mount stale and waits for the selected service to return. It delegates the replacement root to the VFS and replaces the exact mount without removing nested mounts. The installed driver catalog is reloaded after all configured mounts are healthy again.

The current image configuration selects a FAT32 service by volume ID as `/`. Device discovery and FAT32 service publication are described by the [device-manager](../device-manager/index.md) and [registry](../registry/index.md) chapters.

## Pivot sequence

`init_root_pivot()` in `userspace/programs/init/src/root_pivot.c` receives a new raw root grant already targeted at the VFS:

1. Acquire the bootfs service.
2. Open its `boot` directory and delegate that directory to the VFS.
3. Submit the new root and saved bootfs directory through `vfs_replace_root()`.

The VFS validates both raw directories, verifies delegation, allocates both mount records, and drops the old root grant before changing the mount table. It then installs `/` and `/boot` together on its serialized server thread. Namespace clients therefore cannot observe an empty root or a new root without `/boot`.

Success transfers both delegated grants to the VFS. Init drops its ordinary bootfs handles. The replacement request is idempotent for the same grants and flags, and the client retries one transport failure.

## Rollback

Validation, delegation checks, and allocation occur before the old root is released. Failure in those stages leaves the existing namespace unchanged, and init revokes the submitted grants. Once the old grant is dropped, the remaining commit consists only of nonfailing in-memory list updates. A lost final reply leaves the committed namespace available for an idempotent retry.
