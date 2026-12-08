# Capability concurrency and teardown

Capability state crosses process, channel, scheduler, and provider lifetimes. The implementation prevents reclamation races with a topology lock, shorter registry locks, atomic references, and one-winner pending-call transitions.

## Locking domains

`capability_topology_lock` serializes grant-tree links, removed state transitions, object publication checks, rights changes, grant counts, active-call counts, and lifecycle eligibility.

The object, capability, channel, process, and pending-call registries are `struct id_table` instances with their own interrupt-saving locks. `id_table_lookup_retain()` performs the object-specific retain callback before releasing the table lock. This closes the gap between finding a table pointer and pinning its storage.

Channel request and lifecycle queues use `channel->lock` plus the request ring's internal lock. Activity signaling occurs after the channel lock is released. Pending-call state does not use the topology lock. It uses atomic state, record references, and its completion semaphore.

Callbacks have different locking rules. Kernel zero-grant callbacks run after the topology lock is released. Grant-change callbacks run synchronously after the topology mutation releases that lock, with retained object and capability references. Their arguments are the change record captured while the lock was held. If another change arrives during the callback, dispatch rechecks the record under the lock and invokes the callback again with the newer state. Final object destruction callbacks run when the last object reference is released and the object is already unpublished.

## Reference ownership

The principal references are:

- Capability and object tables own one reference for each published record.
- An acquired grant or object owns one temporary reference.
- A userspace routing object retains its channel.
- An admitted call owns one object reference until `cap_object_end_call()`.
- A pending userspace call retains its exact channel instance until the pending record is released.
- A queued lifecycle event owns one object reference.
- The pending-call table owns the initial pending-record reference. Reply, receive, and cancellation scans add temporary references.

Topology links do not own references. Removal marks a complete subtree first, detaches it, clears every link, and only then releases table references. No published child can retain a dangling parent link.

## Linearization points

Several APIs combine lookup and mutation under one lock so callers do not need a separate validity check:

- `capability_publish_locked()` validates the parent and target process immediately before table publication.
- `cap_object_acquire_for_use()` validates authority and rights immediately before retaining the object.
- `cap_object_begin_call()` validates authority and `CAP_CALL` immediately before incrementing `active_calls`.
- Conditional object removal checks both counters immediately before table removal.
- Pending completion claims `WAITING` immediately before reply or cancellation owns the result.

The concurrent tests `direct_use_linearizes_against_drop` and `direct_use_linearizes_against_authorization_topology_changes` in `test/capability/lifecycle.c` allow either ordering but reject a mixed result.

## Channel destruction

`channel_destroy()` is restricted to the owner and performs this sequence:

1. Set `closing` under the channel lock.
2. Remove the channel ID from its table.
3. Unregister every routing object whose endpoint is this channel.
4. Cancel every pending call routed through this channel instance.
5. Discard queued lifecycle events.
6. Destroy the activity signal.
7. Release the channel table reference.

New acquisition, retention, and enqueue operations reject the closing channel. Existing references remain valid until their users release them. Pending-call cancellation compares the retained channel instance rather than its reusable numeric ID. A replacement can reuse the removed ID without being selected by teardown of the old instance. Object unregistration removes all dependent grants, while admitted calls finish through cancellation or a reply that had already claimed them.

Endpoint object removal is processed in batches of 16 IDs so the object-table lock is not held across object teardown. Pending-call cancellation also scans in retained batches of 16.

`test/ipc/channel_lifecycle.c` covers ID removal before final reference release, endpoint unpublication, pending-call cancellation, delayed old-instance cancellation after ID reuse, and destruction of every process-owned channel.

## Process disappearance

When a process enters termination, `process_terminate()` immediately calls both `cap_pending_call_cancel_caller()` and `cap_pending_call_cancel_provider()`. This wakes calls made by the process and calls waiting for that process to reply. The completion status is `SYSCALL_STATUS_UNAVAILABLE` when cancellation wins.

Final `process_destroy()` first closes capability admission by moving a live process to `EXITING`. After thread cleanup, `cap_object_cleanup_for_process()` invokes every managed kernel object's process-cleanup callback. The process is then removed from the PID table and `cap_drop_for_process()` drops every grant targeted at it while preserving descendants targeted elsewhere.

The embedded channel state is destroyed later from `process_finalize()` after the final process reference disappears. By then process termination has canceled caller and provider waits. Channel destruction also unregisters userspace routing objects and catches any remaining channel-associated call.

The target-lifetime races in `test/capability/target_lifetime.c` verify that a process in `EXITING` rejects new grants even while a cleanup callback is blocked.

## Reply and cancellation races

Reply, caller cancellation, provider cancellation, channel cancellation, receive failure, and pending-call destruction all compete for the same `WAITING` state. Only the successful compare-and-exchange ends the active call and releases the semaphore.

If cancellation wins while a provider receive is copying, the receive pin keeps the pending record and request allocation alive. The provider can still receive bytes from that pinned record, but a subsequent reply is rejected.

If reply wins first, cancellation records channel or caller closure where applicable but cannot replace the reply result. The reply path still has to acquire the caller and copy its response. Failure to do so completes the call as unavailable.

Dropping or revoking the original grant does not cancel a pending call. Explicit object unpublication also permits an admitted call to reach its existing terminal path. These behaviors follow from the retained object reference and rights snapshot.

## Rollback paths

The syscall layer removes kernel state that userspace did not successfully receive:

- Capability creation destroys the new grant after ID copyout failure. It destroys the routing object only when that syscall created it.
- Delegation destroys the new child after copyout failure.
- Derivation destroys the new grant and only a newly created derived object after copyout failure.
- Channel creation destroys the channel and activity grant after setup or copyout failure.
- Call setup destroys the pending record if request attachment or queue enqueue fails.
- Provider receive failure completes the selected call before returning its own error.
- Reply copy failure completes the caller with unavailable rather than reporting success.

The distinction between a newly created and pre-existing routing object is essential because object creation is deduplicated. `test/syscall/capability_rollback.c`, `test/syscall/channel.c`, and `test/syscall/validation.c` verify these cases.

## Resource limits and current constraints

Each process can own 64 channels. Each channel can queue 16 requests, and the pending-call registry supports 65535 simultaneous calls. Request and response payloads are limited to 8 KiB. Queue or pending-call saturation fails the new call setup and leaves existing entries unchanged.

Capability IDs are never recycled. Pending-call table slots are reusable, but their public IDs include a nonwrapping generation. Object and channel IDs are reused without a generation tag, their values are stable only while the corresponding record remains published and must not be treated as durable identities.

Receive is nonblocking. The activity signal can coalesce notifications, so it is not a count of queued work. There is no kernel timeout attached to a capability call. A caller waits until reply, cancellation, or thread cancellation.

Continue with [channels and synchronous calls](channels-and-calls.md) or [kernel capability providers](kernel-providers.md).
