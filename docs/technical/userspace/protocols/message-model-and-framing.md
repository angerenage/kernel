# Message model and framing

Every userspace protocol call eventually reaches `cap_call()` in `userspace/system/capability.c`. The wrapper requires a valid capability ID, a nonempty request, a request no larger than `CAP_MAX_REQUEST_SIZE`, and a response capacity no larger than `CAP_MAX_RESPONSE_SIZE`. Both limits are 8 KiB in `include/base/cap.h`.

The kernel copies the request before admitting the call and later copies a successful reply into the caller's response range. The provider never receives a pointer into the caller's address space. The complete transport path is documented in [channels and synchronous capability calls](../../core/capability/channels-and-calls.md).

## Delivered request

`channel_recv()` copies request bytes into a buffer supplied by the provider and returns `struct cap_request`. Its important fields are:

- `call_id`, which identifies the pending call to `channel_reply()`
- `caller`, which is the authenticated caller process ID
- `object_id`, which selects the provider-defined object
- `rights`, which is the admitted capability's complete rights snapshot
- `request_size`, which is the copied byte count
- `response_capacity`, which is the maximum reply payload accepted by the caller

The userspace copy has `request` set to the provider buffer and `response` set to null. A provider must not treat process IDs, capability IDs, or rights encoded inside the request payload as authenticated substitutes for these fields.

The kernel snapshots rights when admitting the call. Later revocation does not change `cap_request.rights` for that admitted operation. Providers therefore authorize the current operation from the delivered snapshot, not by rechecking the numeric capability ID.

## Operation headers

Most protocols place an operation number first. Examples include `struct filesystem_request_header`, `struct input_request_header`, `struct block_request_header`, and `struct loader_v1_request_header`. Providers first require enough bytes for this header, copy or inspect it, then select an operation-specific parser.

The kernel does not interpret operation numbers. Unknown values are rejected by the provider, normally with `SYSCALL_STATUS_BAD_ARGUMENT`.

Protocol enums and structures use the target C ABI. They are not marked packed and are not converted to a fixed byte order. Padding, enum width, integer alignment, and endianness therefore follow the target toolchain and architecture. This is sufficient for the current system because communicating programs are built together for one target. It is not a cross-architecture wire format.

## Fixed messages

Fixed operations require an exact request size in the reviewed providers. `dispatch_get_info()` in `userspace/programs/hid_driver/src/input.c`, `dispatch_request()` in `userspace/programs/registry/src/server.c`, and `handle_cancel()` in `userspace/programs/loader/src/server.c` compare `request_size` with the complete request structure.

Providers also check `response_capacity` before constructing a fixed response. A capacity larger than required is accepted. A smaller capacity is rejected before the operation runs where the handler performs that check first.

Reserved fields allow a structure to retain a stable layout while rejecting unrecognized input. Filesystem, VFS, loader, block, Stream, and input handlers commonly require these fields to be zero. This rule belongs to each protocol. It is not enforced by the transport.

## Variable messages

Variable structures use a fixed header followed by length-delimited bytes or entries. Implementations validate sizes before accessing the trailing data.

For example, `handle_load()` in `userspace/programs/loader/src/server.c` performs this sequence for `LOADER_V1_OP_LOAD`:

1. Copy the fixed `loader_v1_load_request` header.
2. Require a nonzero name length and a zero reserved field.
3. Ensure the name fits within the 8 KiB request limit.
4. Require `sizeof(request) + name_size` to equal the delivered request size.
5. Require capacity for the complete fixed response.
6. Pass the exact trailing name bytes to `loader_prepare_program()`.

`dispatch_set_outputs()` in `userspace/programs/hid_driver/src/input.c` similarly bounds an entry count, verifies the exact encoded size, then validates every `input_output_value` before changing state.

Paged responses reverse the calculation. The caller chooses a response capacity. The provider verifies that the requested count fits that capacity, fills at most that many entries, and replies with the fixed header plus the returned entry count. Registry enumeration and input descriptor reads use this pattern.

All arithmetic must be checked before allocation or pointer addition. Current implementations use expressions based on the remaining `CAP_MAX_REQUEST_SIZE`, `CAP_MAX_RESPONSE_SIZE`, or `response_capacity` to avoid multiplication and addition overflow.

## Synchronous execution

`cap_call()` does not return until the provider replies or the kernel cancels the call. A provider may also wait while handling it. `dispatch_set_outputs()` waits on an internal completion Signal after handing the output batch to the driver thread. The client remains blocked and that server thread does not receive another request during the wait.

Most service loops serialize dispatch on one thread. Input services are an exception in organization because a dedicated server thread runs beside the driver, but calls on that endpoint are still dispatched one at a time. Protocol concurrency is therefore determined by the provider implementation, not by the transport interface.

The per-channel request queue contains 16 entries. The activity Signal is coalesced, so providers drain `channel_recv()` until it reports no request before waiting again.
