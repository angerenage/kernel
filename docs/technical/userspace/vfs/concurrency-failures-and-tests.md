# VFS concurrency, failures, and tests

The VFS has one mutable-state thread. Raw provider calls are synchronous and occur on that thread. Mounts, opened directories, rename updates, and lifecycle events therefore need no userspace locks.

This design also means one slow or failed provider call blocks all namespace clients and directory cleanup. The VFS has no timeout, cancellation policy, worker pool, or per-mount isolation beyond the kernel capability-call cancellation rules.

## Failure and rollback boundaries

- Request framing, reserved fields, path shape, rights masks, and response capacity are checked before provider calls.
- Raw transport failures are normally forwarded as syscall failures. Raw domain failures retain their `enum filesystem_status` value.
- Opened node publication and delegation are rolled back when the reply cannot be delivered.
- Raw creation is removed again when opened-handle setup or reply delivery fails. A provider failure during that compensating remove is logged and can leave the entry present.
- Raw remove, rename, and unmount side effects are not rolled back after success if the final client reply fails.
- Mount installation removes its new record on reply failure. Mount and unmount retry once and use idempotent server semantics.
- Mount replacement validates and preallocates the new record before dropping the old provider grant. It preserves nested mounts and detaches directory wrappers backed by the replaced record.
- Root replacement validates and preallocates both new mounts before one serialized commit. Reply loss is handled by idempotent retry.

The server logs a reply failure and continues. A channel receive, event receive, or Signal wait failure terminates the VFS process and lets init restart it.

## Provider disappearance

A mount retains a raw capability rather than the provider process capability. Init separately records the registry owner PID for each configured mount. Filesystem registry notifications wake the supervisor, which reacquires active services and marks a mount stale when its service is absent or has a different owner. A returning provider is delegated to the VFS through the exact-mount replacement operation. Other mounts, including descendants, remain installed during the exchange.

The VFS does not poll providers or discover registry services itself. Operations through a stale mount fail according to the dead provider capability until init installs the replacement. Directory wrappers from the old mount remain detached afterward and must be reopened.

The VFS has no orderly shutdown routine. Process teardown closes its channel and drops mount roots and retained raw directory grants. Client VFS-directory capabilities then become unavailable. Direct raw file capabilities already returned to clients do not belong to the VFS process and can continue while their filesystem provider remains alive.

## Current constraints

- Mount and opened-directory counts have no VFS quota beyond memory and kernel capability limits.
- Paths are limited by the 8 KiB capability request size and by 255 bytes per component.
- There are no symlinks, hard links, mount namespaces, bind mounts, file-descriptor offsets, or cross-filesystem rename. Root replacement is limited to init's pivot from the initial boot namespace.
- The VFS has no operation to list mounts or query provider health. Configured-mount health belongs to init and the registry.
- Synthetic mount reconciliation performs an additional raw open for each immediate synthetic child during enumeration.

## Test coverage

There is no dedicated automated test for `userspace/programs/vfs/`, `userspace/runtime/filesystem.c`, root pivot, or mount reconstruction in the current tree. `userspace/programs/vfs/meson.build` builds the client library and `vfs.elf`, but does not define a test target.

Capability and IPC tests such as `test/capability/calls.c`, `test/capability/delegation.c`, and `test/ipc/capability_queue.c` cover transport primitives only. FAT32 and bootfs are also not exercised through VFS integration tests. Missing coverage includes longest-prefix routing, synthetic enumeration, reply rollback, detached directory behavior, restricted rights, provider restart, and every root-pivot failure point.

The kernel-side cancellation and channel invariants used by this loop are documented in [channels and synchronous calls](../../core/capability/channels-and-calls.md).
