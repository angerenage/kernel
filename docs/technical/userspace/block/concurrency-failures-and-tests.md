# Block concurrency, failures, and tests

The block protocol relies on synchronous capability calls, but the shared API does not add client-side locking. Current providers serialize all block service work in one event loop.

## Provider serialization

`serve()` in both `userspace/lib/ata/src/block_service.c` and `userspace/programs/usb_storage_driver/src/service.c` repeatedly:

1. Drain nonblocking channel requests into one static request buffer.
2. Dispatch and reply to each request before receiving the next.
3. Drain capability lifecycle events.
4. Wait on the channel activity Signal.

There are no provider-state mutexes because one thread owns the session, slice, and buffer arrays. A synchronous ATA or USB transport call blocks the service loop. One slow device command therefore delays every client of that provider process, including calls for other sessions. Atomic byte-range writes perform both partial-block read-modify-write edges and the aligned middle within one dispatch, so other block calls cannot interleave with those edges.

The activity Signal can coalesce notifications. Correctness comes from draining both queues before waiting, not from counting Signal messages. `SYSCALL_STATUS_INTERRUPTED` from the wait is retried.

## Client concurrency

`struct block_device` and `struct block_buffer` contain no locks or reference counts. Concurrent reads can be issued through the same session, but providers execute them sequentially. Callers must synchronize access to shared mapped bytes and must not race transfer, release, or close operations on the same local structures.

## Rollback paths

Providers clean up state that a caller did not successfully receive:

- failed child construction aborts the device builder
- failed session publication releases the reserved session
- failed open reply unpublishes and releases the session
- failed slice publication or reply releases the slice
- failed buffer allocation or delegation releases all provider and transport state
- failed buffer reply revokes the delegated Memory and releases the buffer

Transfers do not have rollback. A transport error can follow partial device work. Multi-call byte-range helpers also retain earlier effects.

`block_buffer_allocate()` attempts provider release if client mapping fails. `block_buffer_release()` tears down the Mapping, AddressSpace grant, Memory grant, and provider buffer in dependency order. It stops at a failed step and retains that handle and every later handle for retry. Successfully released handles are invalidated immediately. `block_device_close()` applies the same retry rule to the session and root grants.

## Client and provider disappearance

When a client drops its session or terminates, the session object's zero-grant lifecycle event causes the provider to revoke client buffer Memory grants and release every buffer. Slice objects remain while any delegated device-manager grant exists.

SATAPI and removable USB providers also check media readiness before open and data operations. Media loss or change replies `SYSCALL_STATUS_UNAVAILABLE`, removes the published child, and tears down the old block objects. The driver waits and republishes after complete geometry and capability probing. Device-manager removal then stops partition and filesystem descendants built from the old media.

When the provider process terminates, the kernel cancels pending calls with `SYSCALL_STATUS_UNAVAILABLE` and destroys routing objects on its channel. Future calls on roots and sessions fail. Device-manager resource records can remain until supervision removes the provider's child subtree, but their userspace routing objects are already gone.

Removing a device record drops the manager's retained resource grant but does not itself revoke roots already acquired by consumers. Those grants can survive record removal while the provider routing object remains alive. Driver supervision normally terminates a failed provider and removes its generation-owned children, which closes both sides.

Capability process cleanup drops grants targeted at the dead provider while preserving descendants targeted at other processes. An abruptly terminated provider can therefore leave a client-side buffer Memory grant or Mapping alive even though its buffer ID and session are unusable. Normal provider cleanup explicitly revokes those grants. Clients must still release their local Mapping and Memory state after call failure.

Provider cleanup also destroys its channel and unpublishes roots, sessions, and slices. The device manager separately removes generation-owned child devices when supervising the failed driver. See [driver launch and supervision](../device-manager/driver-launch-and-supervision.md) and [capability teardown](../../core/capability/concurrency-and-teardown.md).

## Fixed limits

Each ATA or USB block provider process currently has:

- 32 slice slots
- 8 session slots
- 8 buffers per session

Slot exhaustion returns `SYSCALL_STATUS_UNAVAILABLE`. There is no waiting queue or eviction. Object and buffer counters wrap within their namespaces and skip identifiers held by active slots. Channel queues hold 16 calls and protocol request and response payloads are limited to 8 KiB by the capability subsystem.

An ATA provider uses one exclusive AHCI port session. That transport session has 65 buffer slots, enough for all eight buffers in each of the eight ATA block sessions plus the retained SATAPI media probe. Actual allocation can still fail because each slot owns DMA-backed Memory and mappings. Lower-layer allocation failure is collapsed to `SYSCALL_STATUS_FAILED`. USB block buffers do not consume xHCI DMA-buffer slots. USB block buffer size is bounded by one advertised maximum transfer. SATA and SATAPI buffer size is bounded by the AHCI byte maximum.

## Current protocol limits

- The shared API exposes no cancellation token, timeout, partial completion, detailed media error, discard, barrier, or asynchronous queue operation.

These are implementation limits, not additional protocol guarantees.

## Test coverage

There are no focused native or userspace tests for `userspace/lib/block`, the ATA block service, the USB block service, partition slice publication, or block-buffer cleanup. The partition GPT and MBR parsers and FAT32 volume code are built into userspace programs, but no matching test target exercises the complete block protocol in `test/`.

The underlying mechanisms have coverage:

- `test/capability/calls.c`, `test/capability/lifecycle.c`, and `test/capability/revocation.c` cover calls, lifecycle events, and descendant revocation.
- `test/ipc/channel_lifecycle.c` and `test/syscall/channel.c` cover channel teardown and call cancellation.
- `test/kernel_capability/memory.c` covers Memory mapping and last-authority cleanup.
- `test/dma/dma.c` and `test/kernel_capability/dma.c` cover device mappings, bindings, and DMA cleanup used beneath AHCI.

Those tests validate the substrate. They do not verify block-specific range checks, session isolation, partial-block behavior, provider limits, or transport failure mapping.

Return to the [block chapter index](index.md).
