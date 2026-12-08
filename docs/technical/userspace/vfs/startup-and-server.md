# VFS startup and server state

The VFS executable is `userspace/programs/vfs/src/main.c`. It takes no application capabilities and immediately enters `vfs_server_run()` in `server.c`.

## Init ordering

`supervisor_run()` in `userspace/programs/init/src/supervisor.c` launches `vfs.elf` through `bootstrap_launch()` before starting bootfs. Bootstrap loading supplies the ordinary registry capability, heap allocator, and standard streams. The VFS therefore depends on init's bootstrap loader and the registry, but not on any filesystem service.

Readiness is not the existence of a mounted root. `check_vfs_readiness()` acquires `fs/vfs@1.0/root` and opens `/` for reading. Before the first mount, `open_path()` provides an empty synthetic read-only root directory, so this check can succeed.

## Advertisement

`advertise_vfs()` performs these steps:

1. Read the VFS process ID.
2. Create one channel and its activity Signal.
3. Publish object ID 1 to the VFS process with client rights plus `CAP_DELEGATE`.
4. Advertise the object as `fs/vfs@1.0/root` through the registry.

The public client mask is `CAP_CALL | CAP_READ | CAP_WRITE | CAP_MANAGE`. Mount management is therefore available to every process that acquires the ordinary registry service. There is no separate privileged mount-control object.

## In-memory state

`struct vfs_mount` stores a monotonically assigned mount ID, copied absolute path, retained raw root capability, cached root metadata, read-only state, and whether the final path component is synthetic.

`struct vfs_directory` stores a copied absolute path, retained raw directory capability, mount ID, read-only state, and an attached flag. Its object ID is the userspace address of the structure converted to `uint64_t`.

Both collections and `next_mount_id` are process-global variables. There is no persistent mount configuration inside the VFS.

## Dispatch loop

The server drains capability requests, then zero-grants events, then blocks on the channel activity Signal. Requests and lifecycle events use the same single thread. The common channel request queue contains 16 entries.

A zero-grants event for an opened directory causes `cap_unpublish_if_unused()`, removal from the directory list, release of the retained raw capability, and memory cleanup. The service object is never removed this way.

If the VFS exits, init restarts it with exponential backoff. Init clears its mount bookkeeping and rebuilds bootfs and configured mounts. The new VFS has no access to the old process's mount table or opened directory objects.

The reconstruction sequence is described in [bootfs and root pivot](bootfs-and-root-pivot.md).
