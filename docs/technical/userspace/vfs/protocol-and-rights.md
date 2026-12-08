# Filesystem and VFS protocols

`userspace/include/protocol/filesystem.h` defines the raw provider protocol. `userspace/include/protocol/vfs.h` defines the mount-aware broker protocol. Both are version 1.0 beta and use `struct filesystem_request_header` as their operation prefix.

## Raw filesystem objects

A raw provider exposes file and directory capability objects. `struct filesystem_node_info` reports file or directory type, read-only and mount-point flags, and byte size. The raw protocol defines:

- file information, positional read, positional write, and resize
- directory information, open, enumeration, file creation, directory creation, remove, deferred remove, sync, and rename

The protocol does not define seek state. Reads and writes carry explicit 64-bit offsets. Enumeration uses a numeric offset and is not a snapshot. Providers implement storage semantics, zero filling, durable synchronization, and atomic raw rename.

Every call needs `CAP_CALL`. Information, read, open, and enumeration need `CAP_READ`. Mutations need `CAP_WRITE`. A caller requests any subset of `CAP_READ | CAP_WRITE | CAP_MANAGE | CAP_DELEGATE` for a returned node, and the provider adds `CAP_CALL`.

`struct filesystem_call_result` in `userspace/include/runtime/filesystem.h` keeps transport status separate from `enum filesystem_status`. A well-framed domain failure returns `SYSCALL_STATUS_OK` with only `struct filesystem_response_header`. The runtime helpers in `userspace/runtime/filesystem.c` reject malformed status values, response sizes, node types, entry names, and capability IDs.

## VFS objects

The service object implements absolute open, create, remove, rename, mount, exact mount replacement, unmount, and atomic root replacement. It requires read rights for namespace lookup, write rights for mutations, and manage rights for mount changes. The ordinary service grant carries call, read, write, manage, and delegate rights. Delegate authority is needed by clients that open executables or other nodes for later transfer. Absolute open and creation also require every requested node right to be present in the authenticated service grant. A deliberately restricted service grant therefore cannot create stronger returned authority.

Files returned by the VFS are raw provider capabilities. Direct file calls therefore use `FILESYSTEM_FILE_OP_*`, not a VFS operation. Directories returned by the VFS are objects on the VFS channel and use `VFS_DIRECTORY_OP_*`. Their operation numbers deliberately differ from part of the raw directory protocol.

The VFS directory surface supports information, enumeration, relative open and creation, remove, deferred remove, sync, and rename. There is no relative mount operation. Mount changes always use the global service and an absolute path.

## Rights propagation

`open_raw_node()` requests the client rights plus `CAP_READ | CAP_DELEGATE` from the raw provider for paths below a mount root. `CAP_READ` lets the VFS inspect or retain the node, while `CAP_DELEGATE` lets it transfer file capabilities. At the exact mount root, it retains `CAP_CALL | CAP_READ` and also retains `CAP_WRITE` when the returned VFS directory is writable. Newly created directories follow the same rule. This gives writable directory wrappers enough provider authority for `SYNC` without adding write authority to read-only wrappers.

`reply_open_file()` delegates exactly `CAP_CALL | requested rights` to the client and drops the VFS temporary grant. `reply_open_directory()` instead publishes a VFS object with the same client rights and retains the raw directory capability.

Absolute and directory-relative open and creation reject requested rights outside the caller's authenticated VFS grant.

The transfer and lifetime paths are detailed in [opened nodes and namespace operations](opened-nodes-and-operations.md).
