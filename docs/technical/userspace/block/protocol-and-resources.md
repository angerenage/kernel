# Block protocol and device resources

`userspace/include/runtime/block.h` defines a fixed-layout request and response protocol carried by synchronous capability calls. Every request begins with `struct block_request_header`. Providers require exact request sizes for all current operations and reject nonzero reserved fields where those fields exist.

## Operations

Root capabilities accept:

- `BLOCK_OP_OPEN`, which creates a session and returns geometry and feature flags
- `BLOCK_OP_SLICE`, which creates another root restricted to a block interval

Session capabilities accept:

- `BLOCK_OP_ALLOCATE_BUFFER`
- `BLOCK_OP_READ`
- `BLOCK_OP_WRITE`
- `BLOCK_OP_WRITE_BYTES`
- `BLOCK_OP_FLUSH`
- `BLOCK_OP_RELEASE_BUFFER`

Read and write success returns an empty response and acknowledges the complete requested block count. The protocol does not represent a short successful transfer.

`BLOCK_OP_WRITE_BYTES` carries source and scratch buffer IDs plus a byte interval. The provider performs any partial-block preservation and all aligned writes before replying. This keeps the complete byte-range write inside one serialized provider dispatch.

The ATA and USB providers reject an operation sent to the wrong object kind. Calls require `CAP_CALL` through the kernel call path. Providers additionally check `CAP_READ` for open, slice, allocation, read, and release. Write and flush require `CAP_WRITE`.

## Device-manager publication

`ata_block_service_run()` in `userspace/lib/ata/src/block_service.c` and `usb_msc_block_service_run()` in `userspace/programs/usb_storage_driver/src/service.c` follow the same publication sequence:

1. Create a channel and publish provider object `1` with block driver rights plus `CAP_DELEGATE`.
2. Begin a device-manager child beneath the transport device.
3. Add `block:disk` and `block:device` compatible IDs.
4. Add `block_count`, `block_size`, `max_transfer_blocks`, `writable`, `removable`, and `flush_supported` properties.
5. Add the root capability as resource name `block` with the maximum client rights.
6. Commit the child, then serve capability calls on the channel.

The device manager retains its delegated grant and limits later acquisition to the stored resource-rights mask. `device_resource_acquire()` is used by `block_device_open_with_rights()` in `userspace/lib/block/src/block.c`. This is device discovery, not registry advertisement.

The device properties are descriptive metadata used during discovery and diagnostics. Clients obtain operational geometry and flags from `BLOCK_OP_OPEN`. The client library does not read the properties to validate the open response.

ATA and USB publication store `BLOCK_DRIVER_RIGHTS` for writable media and `BLOCK_READER_RIGHTS` for read-only media. USB determines this from the SCSI write-protect state. See [provider differences](providers-and-consumers.md).

## Root and session rights

The public rights masks are:

| Mask | Rights | Use |
|---|---|---|
| `BLOCK_READER_RIGHTS` | `CAP_CALL | CAP_READ` | Open and read a device |
| `BLOCK_DRIVER_RIGHTS` | reader rights plus `CAP_WRITE` | Write and flush when supported |
| `BLOCK_BUFFER_RIGHTS` | call, read, write, map, and delegate | Map or further delegate returned Memory |

`block_device_open()` requests driver rights. `block_device_open_read_only()` requests reader rights. The partition and FAT32 drivers first try the writable form and fall back to the read-only form when resource acquisition or open fails.

The returned session has call, read, and optionally write rights. Its writable and flush flags also reflect the rights granted to that session, so a read-only open does not advertise operations that require `CAP_WRITE`. It never has `CAP_DELEGATE`. A client cannot transfer the session through the ordinary delegation syscall. Slice roots do include `CAP_DELEGATE` because they are intended to be attached to new device-manager children.

## Geometry and flags

`struct block_open_response` returns:

- a nonzero `block_count`
- a nonzero `block_size`
- a nonzero `max_transfer_blocks`
- `BLOCK_DEVICE_WRITABLE`, `BLOCK_DEVICE_FLUSH_SUPPORTED`, and `BLOCK_DEVICE_REMOVABLE`

`open_session()` rejects unknown flags, a nonzero reserved field, an invalid session capability, and a transfer geometry whose maximum byte count overflows `uint32_t`. The values are copied into `struct block_device` and do not change during that session.

The protocol has no media-generation field and no in-place geometry refresh operation. Removable providers validate readiness before open and media operations. A failed readiness check withdraws the published child and invalidates the old sessions. The driver waits for ready media, probes its geometry, and publishes a new block child rather than changing an existing session.

## Status conventions

Current providers use:

- `SYSCALL_STATUS_BAD_ARGUMENT` for malformed sizes, reserved fields, unknown IDs, or out-of-range requests
- `SYSCALL_STATUS_DENIED` for missing rights or an invalid session caller in the ATA provider
- `SYSCALL_STATUS_UNAVAILABLE` when fixed session, slice, or buffer slots are exhausted, or when ATA flush is unsupported
- `SYSCALL_STATUS_FAILED` for allocation, transport, backend, or reply-related setup failures

The wire protocol does not define transport-specific error records. ATA task-file errors, SCSI status, and USB Bulk-Only Transport failures are collapsed to `SYSCALL_STATUS_FAILED` at this boundary.

Malformed status is not fully uniform. A request shorter than `struct block_request_header` produces `SYSCALL_STATUS_BAD_ARGUMENT` in the ATA provider and `SYSCALL_STATUS_DENIED` in the USB provider because USB combines its size and `CAP_CALL` check.

Continue with [sessions and restricted slices](sessions-and-slices.md) or [transfers and byte ranges](transfers-and-byte-ranges.md).
