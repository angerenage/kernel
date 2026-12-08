# Sessions and restricted slices

Provider roots describe shareable regions. Sessions hold per-client operational state. Slice roots describe subregions that can be transferred independently and opened into new sessions.

## Opening a session

`block_device_open_with_rights()` in `userspace/lib/block/src/block.c` performs this sequence:

1. Acquire resource `block` from the device manager with reader or driver rights.
2. Send `BLOCK_OP_OPEN` to the acquired root.
3. Validate the response capability, geometry, flags, and reserved field.
4. Retain the root and session in `struct block_device`.
5. On any failure, attempt to drop every capability obtained so far. A handle whose drop fails remains in the output structure so cleanup can be retried.

The provider allocates one fixed session slot. `struct ata_block_session` and `struct msc_block_session` store the object ID, the absolute region offset, region length, next buffer ID, and eight buffer slots. The ATA form also stores the authenticated caller PID.

The provider publishes the session directly to `call->caller`. If capability publication or reply delivery fails, it unpublishes the object and releases the slot. This prevents an unreachable session from consuming provider capacity.

ATA dispatch requires `session->caller == call->caller`. The USB provider does not store that PID. Its session is still published directly to the caller without `CAP_DELEGATE`, so another ordinary process cannot acquire that grant. The provider process remains authorized as the endpoint owner under the capability rules.

## Session isolation

Buffer identifiers start at one independently in each session. Transfer and release dispatch first select the session object and then search only that session's eight buffer slots. The same numeric buffer ID can exist in multiple sessions without aliasing. Allocation wraps at the end of the identifier space and skips every live buffer ID before returning a value.

A session opened on a slice records that slice's absolute offset and count. Clients submit indices relative to zero. Providers validate against the session count and add the stored offset only after validation.

Sessions retain immutable geometry. Removable media is never substituted behind an existing session. Loss of readiness withdraws the provider child and unpublishes its roots and sessions, while later media receives newly probed objects.

Sessions do not contain a protocol close operation. `block_device_close()` drops the session grant and root grant in that order. It returns the first drop failure and retains that capability and the later capability for a retry. The provider receives `CHANNEL_EVENT_CAP_ZERO_GRANTS` for the session object and reclaims its buffers and slot only when conditional unpublication confirms that no new grant exists. Callers must release their local buffer mappings before close because `block_device_close()` cannot discover `struct block_buffer` values held by the caller.

## Creating a slice

`block_device_slice()` validates a nonempty range inside the opened device, then sends `BLOCK_OP_SLICE` to the retained root rather than the session. Both providers:

1. Resolve the root or existing slice object to an absolute offset and count.
2. Validate the requested interval without subtraction overflow.
3. Reserve one of 32 slice slots.
4. Store the absolute offset and requested count.
5. Publish a new root to the caller with inherited read and write rights plus `CAP_DELEGATE`.
6. Roll back the object and slot if publication or reply fails.

This is not the kernel `cap_derive` operation. The provider allocates slice state, assigns a provider object ID, and publishes a fresh userspace routing object. The new grant includes `CAP_DELEGATE` even though an acquired device resource normally does not. Its read and write rights remain limited by the calling root.

Because slices are accepted as root objects, slicing can be nested. Each new interval is checked relative to its parent and stored as an absolute interval in the original device.

## Partition publication

`partition_service_run()` in `userspace/programs/partition_driver/src/service.c` is not another block provider. It uses `block_device_slice()` on the disk provider for each parsed partition.

The partition flow is:

1. Convert the partition table's byte offset and byte length into the parent device's logical blocks.
2. Reject an interval not aligned to the parent `block_size`.
3. Ask the original provider for a restricted slice root.
4. Create a device-manager child with scheme-specific and generic block compatible IDs.
5. Attach the slice as resource `block`, limited to reader or driver rights according to the parent session.
6. Commit the child and drop the partition driver's temporary slice grant.

The device manager's retained descendant keeps the slice object in use after the partition driver closes its disk session. Open calls on the partition child therefore reach the original SATA, SATAPI, or USB provider directly. The partition driver waits for shutdown only to retain its declared children through the device-manager binding lifecycle.

## Slice and session lifetime

A slice slot is reclaimed when its last grant disappears and `cap_unpublish_if_unused()` succeeds. Dropping an intermediate grant preserves descendants by reparenting them, so a device-manager grant can keep the slice live after the creator drops its handle.

A session cannot normally have delegated descendants because it lacks `CAP_DELEGATE`. Its zero-grant event therefore marks the end of client use.

Provider object IDs and buffer IDs are process-local and are not durable identities. Slice and session allocation wraps within their separate object ranges and skips live IDs. A bounded search covers every active slot plus one candidate, so counter wrap cannot alias an active object.

Continue with [transfer buffers and DMA ownership](buffers-and-dma.md) or [concurrency and cleanup](concurrency-failures-and-tests.md).
