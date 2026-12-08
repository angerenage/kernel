# Mount lifecycle

Mount requests carry a raw root capability that the caller has already delegated to the VFS process. `vfs_directory_mount()` in `userspace/programs/vfs/lib/vfs.c` only serializes that capability ID. It does not delegate it.

## Installation

`handle_mount()` in `server.c` performs these steps:

1. Require `CAP_CALL | CAP_MANAGE`, exact framing, one supported flag, and a normalized absolute path.
2. Reject an existing mount at the exact path.
3. Inspect the target through the current mount table.
4. Require an existing target to be a directory, or require the immediate parent of a missing non-root target to be a directory.
5. Query the submitted raw root and require a directory.
6. Delegate a read probe back to the VFS process and drop it. This verifies that the submitted grant is usable and delegable by the VFS.
7. Allocate `struct vfs_mount`, cache root metadata, and insert it before replying.

Mount IDs are nonzero process-local counters. Allocation skips every ID still present in the mount list after counter wrap, so a new record cannot attach existing directory handles to an unrelated mount.

The first mount at `/` is allowed when no mount exists. A missing non-root final component becomes a synthetic mount point. Missing intermediate components are not created. An existing directory is overlaid and its contents reappear after unmount.

Read-only state is set by `VFS_MOUNT_READ_ONLY` or the raw root's read-only metadata. The VFS rejects write requests through that mount. This does not attenuate the retained raw capability and cannot restrict clients that already hold direct provider capabilities.

## Mount topology

Nested mounts are allowed. A mount with descendants cannot be unmounted. Directory enumeration replaces metadata for an existing covered entry and appends synthetic mount entries after raw entries. Before appending a synthetic entry, the VFS probes the same path through the backing raw mount. A raw entry created after mounting is patched as the mount point and suppresses the synthetic duplicate. Opened mount roots report `FILESYSTEM_NODE_MOUNT_POINT`.

## Unmount and replacement

`remove_mount()` first drops the retained root capability, then unlinks and frees the mount. Every VFS directory associated with that mount ID becomes detached. Path operations on those directory objects return busy. Their retained raw capabilities remain until the last directory grant disappears, and information and enumeration can still use them.

Raw file capabilities already returned to clients do not pass through the VFS and remain subject only to the provider's lifetime. Dropping the mount root does not revoke them.

`VFS_OP_REPLACE_MOUNT` requires an exact existing mount. It validates and allocates the submitted root before dropping the old grant, then exchanges the mount record on the serialized server thread. Nested mounts remain installed. Directory wrappers associated with the replaced record become detached, while direct raw node capabilities retain their provider-defined lifetime. Repeating the committed request with the same grant and flags succeeds.

A second ordinary mount at the same path returns already exists. Unmount still rejects a mount with descendants.

Root pivot is the narrow exception. `VFS_OP_REPLACE_ROOT` requires the current namespace to contain only `/`. It prepares a submitted root and read-only boot directory, releases the old root, then installs `/` and `/boot` in one serialized commit. Existing directory wrappers from the old root become detached. Repeating the committed request with the same grants and flags succeeds.

Mount, replacement, and unmount helpers retry one transport failure. Repeating a mount or replacement with the same path, submitted root grant, and flags succeeds without adding a second record. Unmounting an absent path also succeeds. These rules make the operations idempotent for reply-loss recovery. Mount installation still removes its new in-memory record when its reply cannot be delivered, allowing the retry to install it again.

The concrete root replacement sequence is documented in [bootfs and root pivot](bootfs-and-root-pivot.md).
