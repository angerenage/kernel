# Protocol families and test coverage

The implemented protocols fall into a small number of families. The family describes discovery and lifetime, not a separate transport.

## Generic capability interfaces

| Interface | Definition and client | Providers and consumers | Lifetime model |
| --- | --- | --- | --- |
| Blob | `userspace/include/runtime/blob.h`, `userspace/runtime/blob.c` | Boot modules and file-like immutable sources | The capability names immutable bytes |
| Stream | `userspace/include/runtime/stream.h`, `userspace/runtime/stream.c` | Serial output, terminal paths, pipes, diagnostics | Grants share provider-owned cursors for one Stream object |
| Raw filesystem | `userspace/include/protocol/filesystem.h`, `userspace/runtime/filesystem.c` | bootfs and FAT32 provide it, VFS and loader consume it | Opened-node state follows node capabilities |

Blob and Stream do not define registry identities. They can be implemented by any object whose provider honors the operation contract.

## Registry-visible services

| Service protocol | Definition | Primary provider | Detailed chapter |
| --- | --- | --- | --- |
| Registry | `userspace/include/runtime/registry.h` | `userspace/programs/registry/` | [Registry](../registry/index.md) |
| VFS | `userspace/include/protocol/vfs.h` | `userspace/programs/vfs/` | [VFS](../vfs/index.md) |
| Loader | `userspace/include/protocol/loader.h` | `userspace/programs/loader/` | [Program loading](../program-loading/index.md) |
| Input device | `userspace/include/protocol/input.h` | HID and PS/2 input providers | [Input and terminal](../input-and-terminal/index.md) |
| Input manager and text stages | Program-local protocol headers | input manager, keyboard controller, text input | [Input and terminal](../input-and-terminal/index.md) |
| Terminal and TTY session | Program-local protocol headers | terminal and TTY session services | [Input and terminal](../input-and-terminal/index.md) |
| Device-manager control | `userspace/include/protocol/device_manager_control.h` | device manager | [Device manager](../device-manager/index.md) |

Registry-visible services publish a stable service object and advertise a restricted grant. Calls can return further capabilities with their own state and lifetime.

## Device resources and sessions

The device manager exposes resource capabilities through `userspace/programs/device_manager/include/protocol/device.h`. A driver or consumer first obtains a device capability, then acquires a named resource.

The shared block interface in `userspace/include/runtime/block.h` creates sessions, provider-owned transfer buffers, and restricted slices. It is documented in [userspace block devices](../block/index.md).

Transport protocols such as AHCI, PS/2, USB, and PCI control live beside their providers. They connect a small set of drivers and libraries. Their request framing and rights checks use the same capability-call model, while hardware-specific operation semantics remain outside this chapter.

## Direct implementation coverage

The native test suite exercises the transport properties on which every userspace protocol relies:

- `test/syscall/capability.c` covers request and response copying, reply delivery, status propagation, and failed delivery
- `test/syscall/capability_rollback.c` covers rejection before provider side effects and syscall rollback
- `test/capability/calls.c` covers pending-call state transitions, cancellation, and stale call IDs
- `test/ipc/capability_queue.c` covers FIFO admission, the 16-entry queue limit, and activity notification
- `test/ipc/channel_lifecycle.c` covers channel ownership, provider disappearance, pending-call cancellation, and endpoint teardown
- `test/capability/lifecycle.c` and `test/capability/target_lifetime.c` cover grant and process lifetime interactions
- `userspace/programs/loader/test/lifecycle.c` covers abandoned and terminal loading-object cleanup

Most userspace message parsers and runtime clients are built as part of the userspace image but do not have direct native protocol tests. Their current validation evidence comes from the provider and client implementations plus end-to-end use by the boot image. Service-specific chapters identify narrower tests where they exist.

## Navigation from code

When studying or extending a protocol, the shortest implementation path is:

1. Read its protocol or runtime header for operation numbers, message layouts, and declared rights.
2. Read the client helper to see local validation and response interpretation.
3. Read the provider dispatch function to see authenticated rights checks and actual accepted framing.
4. Follow returned or accepted capability IDs to the delegation, publication, revoke, drop, and lifecycle-event paths.
5. Check the service's Meson file for the exact consumers that compile against a program-local header.

This order distinguishes comments in a protocol definition from behavior enforced by both ends of the current implementation.
