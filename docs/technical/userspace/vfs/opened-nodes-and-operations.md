# Opened nodes and namespace operations

`open_path()` selects a mount and asks the raw provider for the requested node. With no mounts, only `/` exists as an empty read-only VFS directory.

## Files

For a file, `reply_open_file()` delegates `CAP_CALL` plus the requested rights directly to the authenticated client and drops the VFS grant. Subsequent information, read, write, and resize calls go directly to the raw provider.

If delegation fails, the temporary raw grant is dropped. If the open reply fails, the new client grant is revoked. The VFS keeps no file table.

## Directories

For a directory, `reply_open_directory()` copies the absolute path, retains the raw grant, publishes a new VFS object directly to the client, and links it into the directory list. Allocation, publication, or reply failure unpublishes the object where needed and drops the raw grant.

The wrapper is required because later relative operations may cross a nested mount. It also lets rename update saved paths and lets remove or unmount detach affected handles.

The directory object remains alive while any derived grant exists. Zero-grants cleanup is the only normal reclamation path. Unmount does not forcibly revoke it.

## Enumeration

`handle_directory_enumerate()` obtains raw entries and total count from the retained raw directory. `patch_enumeration()` replaces metadata for entries covered by mounts. Synthetic immediate-child mounts are counted and appended after the raw range.

Enumeration offsets combine the raw range followed by the synthetic range. Like the raw protocol, this is not a snapshot. Mount or directory mutation can change offsets and totals between calls.

## Mutations

Create, remove, and rename resolve through the mount table and invoke the selected mount's raw root. Successful remove detaches open VFS directories at or below the removed path. Successful rename applies preallocated path changes to open directories in the renamed subtree.

After raw creation succeeds, the VFS tracks whether the opened handle was delivered successfully. Allocation, publication, delegation, capability cleanup, or reply failure triggers a compensating remove through the same mounted root. A failed compensating remove is reported with the original path and both transport and filesystem status. In that exceptional case the namespace entry can remain even though the caller did not receive a handle.

See [filesystem and VFS protocols](protocol-and-rights.md) for the wire operations and [mount lifecycle](mount-lifecycle.md) for detached-handle behavior.
