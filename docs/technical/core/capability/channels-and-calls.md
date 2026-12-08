# Channels and synchronous capability calls

Channels carry calls to userspace providers. Kernel-provider calls use the same public syscall but do not enter a channel. The shared ABI structures and limits are in `include/base/cap.h` and `include/base/channel.h`.

## Channel state

`struct channel` in `include/core/channel.h` contains one owner PID, a 16-entry `struct cap_request` ring, a separate linked queue for lifecycle events, an optional activity signal, a closing flag, and an atomic reference count.

`channel_create()` allocates the record, optional signal, and request ring before publishing a reusable channel ID. `syscall_channel_create()` then adds the pointer to the current process's fixed 64-slot `process_channel_state`. The process list does not add another reference. It records which table-owned channels must be destroyed during process finalization.

The syscall validates output ranges before creation. If process registration, activity-capability creation, or copyout fails, it removes the process-list entry and destroys the channel. If the channel ID copy succeeds but the later activity-capability copy fails, the first output can contain an ID that has already been invalidated.

`channel_acquire()` pins an open table entry. `channel_retain()` pins a pointer that is already protected by another reference. Both reject a channel after closure begins. `channel_release()` frees the ring and record only after table ownership, routing objects, and in-flight users have released their references.

## Call validation and admission

`syscall_cap_call()` in `kernel/src/syscall/capability.c` performs these steps before provider dispatch:

1. Acquire the capability record.
2. Require a nonempty request no larger than 8 KiB.
3. Require a response capacity no larger than 8 KiB and consistent pointer and size values.
4. Allocate a kernel request buffer and copy the full request from the caller.
5. Validate and fault in the complete caller response range.
6. Call `cap_object_begin_call()` to recheck publication, authorization, and `CAP_CALL` under the topology lock.

Call admission retains the routing object, increments `active_calls`, and snapshots the complete current rights mask. Request copying and response validation happen first, so a rejected buffer cannot cause a provider side effect. `test/syscall/capability_rollback.c` verifies this ordering.

Revocation after admission blocks later operations but does not alter `req.rights` and does not stop the admitted call. The request's `cap_id` is informational after admission and may already be removed when a provider examines it.

## Kernel-provider call path

For an object with no endpoint, the syscall allocates a separate kernel response buffer when needed and invokes `object->handler` on the caller's syscall thread. The handler receives `CAP_CALL_ID_INVALID`, authenticated caller and object IDs, the rights snapshot, the kernel request buffer, and the writable kernel response buffer.

The handler returns a `syscall_result_t`. A successful value is the response byte count. A count larger than the caller capacity is converted to `SYSCALL_STATUS_FAILED`. The syscall ends the active call before copying the response to userspace, then frees both kernel buffers.

No channel, pending-call record, provider process, or scheduler wait is involved. More details are in [kernel capability providers](kernel-providers.md).

## Userspace-provider call path

For an object with an endpoint, the admitted object reference moves into a new `struct cap_pending_call` from `include/core/capability_call.h`.

1. The syscall retains the endpoint.
2. `cap_pending_call_create()` retains the endpoint, publishes a generation-tagged call ID, and initializes a zero-count completion semaphore.
3. The pending record takes ownership of the admitted object reference.
4. `cap_pending_call_attach_request()` takes ownership of the kernel request buffer.
5. `channel_enqueue_cap_request()` copies the request description into the ring while the channel is open.
6. The syscall releases its endpoint and capability references.
7. `cap_pending_call_wait()` blocks cancelably on the completion semaphore.
8. After completion, the caller removes the pending table entry and releases its final record reference.

The ring copy contains a kernel request pointer, but receive never dereferences that queued pointer. It uses only the call ID to acquire the pending record, then obtains the current pinned request pointer from that record. A canceled queue entry is skipped when its call ID no longer resolves.

The channel activity signal is advisory. A successful request or lifecycle enqueue sends a coalesced zero payload after the channel lock is released. Providers must drain receive operations because several enqueues can correspond to one remembered signal publication.

## Provider receive

`syscall_cap_recv()` is nonblocking and restricted to the channel owner. It dequeues until it finds a call that still exists, belongs to that provider PID, has a request buffer, and remains in `WAITING` state.

`cap_pending_call_prepare_receive()` retains the pending record before returning its request pointer. This pin keeps the request allocation alive if cancellation removes the table entry during the copy.

The syscall copies request bytes into the provider buffer, then copies a rewritten `struct cap_request` to the provider. In that description, `request` points to the provider buffer and `response` is null. A too-small buffer or either copy failure completes the call with `SYSCALL_STATUS_FAILED`, releases the receive pin, and returns an argument error to the provider.

The receive operation does not claim the call. Cancellation can complete it while copying proceeds. The pin prevents use-after-free, and a later reply is rejected because the call is no longer `WAITING`.

## Reply handling

`syscall_cap_reply()` accepts only `OK`, `BAD_ARGUMENT`, `DENIED`, `FAILED`, and `UNAVAILABLE`. Error replies must have no payload. The provider response must fit both the 8 KiB ABI limit and the caller's declared capacity.

`cap_pending_call_prepare_reply()` verifies the provider PID and atomically claims `WAITING` to `REPLYING`. After that transition, cancellation cannot win the call.

For a successful payload, `syscall_cap_reply_deliver()` acquires the caller process and copies directly from the provider address space to the caller's previously validated destination. Validation at call time does not pin the caller mapping. If the caller disappeared or the range can no longer be copied, the call completes as `SYSCALL_STATUS_UNAVAILABLE` and the reply syscall returns the same failure.

Only after delivery does `cap_pending_call_finish_reply()` publish the provider status and byte count, move the state to `COMPLETED`, end the active object call, and release the semaphore. The caller therefore cannot observe a successful completion before its response bytes are installed.

## Pending-call states

The states in `core/capability_call.c` are:

- `WAITING`, which can be claimed by reply, explicit failure, cancellation, or local destruction
- `REPLYING`, which is exclusively owned by the winning completion path
- `COMPLETED`, whose result is visible after the semaphore acquisition

Every contender uses one compare-and-exchange from `WAITING` to `REPLYING`. Exactly one path calls `cap_pending_call_complete()`. That function clears the record's object pointer before ending the call, publishes the result with a release store, and wakes the caller.

`test/capability/calls.c`, `test/syscall/capability.c`, and `test/ipc/capability_queue.c` cover bounded replies, response delivery ordering, cancellation, FIFO queueing, and queue saturation.

Pending-call IDs combine a reusable 16-bit table slot with a nonwrapping 48-bit generation. Lookup requires both parts to match, so a canceled call can leave a stale queue entry without letting it identify a later call in the same slot. Receive discards the stale entry when lookup rejects its generation. `test/capability/calls.c` forces slot reuse and verifies that only the later request can be received.

## Transport errors

The syscall surface intentionally does not expose every internal `enum cap_result` value:

- Invalid, absent, unauthorized, revoked, or insufficient call grants normally become `SYSCALL_STATUS_BAD_ARGUMENT`.
- Request allocation and pending-record allocation failures become `SYSCALL_STATUS_FAILED`.
- A full request queue becomes `SYSCALL_STATUS_FAILED` for the new caller.
- Endpoint retention failure after admission becomes `SYSCALL_STATUS_UNAVAILABLE`.
- Caller, provider, or channel cancellation completes an admitted userspace call as `SYSCALL_STATUS_UNAVAILABLE`.
- A reply from the wrong provider returns `SYSCALL_STATUS_DENIED` to that provider.
- An oversized reply or reply to a missing or completed call is rejected as a bad argument.

An error returned to a provider receive or reply syscall is separate from the terminal result delivered to the waiting caller. Receive copy failure, for example, reports the provider's invalid buffer and completes the caller with `SYSCALL_STATUS_FAILED`.

Teardown races and rollback are detailed in [concurrency and teardown](concurrency-and-teardown.md).
