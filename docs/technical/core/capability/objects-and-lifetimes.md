# Capability objects, grants, and lifetimes

`core/capability.c` stores provider routing separately from process authority. The structures and callback types are declared in `include/core/capability.h`.

## Capability objects

`struct cap_object` contains:

- `cap_object_id`, the kernel registry ID
- `object_id`, the provider-visible resource identifier
- either `endpoint` for a userspace provider or `handler` for a kernel provider
- optional process cleanup, final destruction, zero-grant, and grant-change callbacks
- `grant_count`, `active_calls`, `event_pending`, and an atomic reference count

The object table owns one reference while an object is published. A userspace object also retains its endpoint channel. Final `cap_object_release()` calls the optional destruction callback, releases the endpoint, and frees the record only when every table, call, event, and direct-use reference has gone.

For userspace providers, `cap_object_create()` deduplicates by endpoint pointer and provider `object_id`. For kernel providers, `cap_object_create_kernel_observed()` deduplicates by `object_id` and handler function. Cleanup callbacks are not part of either key. If a matching object already exists, the create function returns its existing ID and reports `out_created` as false.

Creation allocates a candidate outside the object-table lock, then rechecks for a competing publication while holding that lock. When no match exists, ID allocation and initialization of the candidate's `cap_object_id` occur in the same locked region. Releasing the table lock publishes a fully initialized record. A temporary creator reference keeps the winning candidate alive through publication, while a losing unpublished candidate is released. `test/capability/objects.c` covers deduplication, removal, and retained references. The concurrent Signal grant test in `test/ipc/signal.c` covers first publication and publication after object replacement.

## Userspace publication

`syscall_cap_create()` in `kernel/src/syscall/capability.c` requires the caller to own the selected endpoint. It creates or reuses the endpoint and provider-object-ID pair, then creates a grant for the requested target process. The optional parent is `CAP_ID_INVALID` for a root, otherwise it must be an authorized grant on a different object carrying `CAP_DERIVE`. A derived grant has independent rights and shares only the lifetime dependency with its parent. The capability ID is both the syscall return value and, when requested, copied to an output pointer.

Core accepts the requested 64-bit rights mask as opaque data at this point. It does not require a known-rights mask or a nonzero value. Protocols and later operations decide which bits have meaning. The endpoint owner remains authorized for grants routed to that endpoint even when another process is their direct target.

If grant publication or copyout fails, the syscall removes the new grant. It attempts to remove the routing object only when this syscall created it and the object remains unused, preserving pre-existing objects and concurrent successful publications. These cases are covered by `test/syscall/capability_rollback.c`.

## Capability grants

`struct capability` contains its global `cap_id`, routing-object ID, target PID, current rights, tree links, removed flag, and atomic reference count. The capability table owns the initial reference after publication.

`cap_create()` first retains the routing object. Under `capability_topology_lock`, `capability_publish_locked()` acquires the target process and locks it. Publication succeeds only while the target is `PROCESS_STATE_NEW` or `PROCESS_STATE_RUNNING`. This closes grant admission before process cleanup begins.

Capability IDs use `id_table_alloc_fresh()`, so removed grant IDs are not reused. Pending-call IDs pair a reusable table slot with a nonwrapping generation, so stale queued requests and replies cannot name a later call. Object and channel tables use reusable IDs without a generation tag.

If a parent is supplied, it must still be published and the new rights must be a subset of the parent's current rights. Core does not require parent and child to reference the same routing object. Kernel derivation uses that property to attach a capability for a new object beneath the authority that created it.

## Borrowed and retained pointers

`cap_lookup()` and `cap_object_lookup()` return borrowed pointers. They are safe only when another invariant prevents concurrent removal. Normal syscall and subsystem code uses `cap_acquire()` or `cap_object_acquire()`.

An acquired grant can outlive table removal, but `removed` becomes true and the record no longer authorizes operations. Removal clears its topology links before the table reference is released. This lets retained diagnostic or cleanup users inspect immutable fields without keeping authority alive.

An acquired object can outlive unpublication. Its `object_id`, handler, and endpoint remain valid until the final reference. It is no longer discoverable through the object table and cannot receive new grants or calls.

`test/capability/capabilities.c` verifies both retained-record cases and confirms that tree links do not retain parent records.

## Grant and call counts

Grant publication increments `grant_count`. Drop, subtree removal, object destruction, and process cleanup decrement it once for every removed grant. Rights reduction does not change the count. A derived grant counts against its own routing object even when its parent belongs to another object.

`cap_object_begin_call()` increments `active_calls` and transfers a retained object reference to the admitted call. `cap_object_end_call()` decrements the count, schedules an eligible zero-grant event, and releases that reference. Calling it when the count is already zero is an invariant violation and enters `hcf()`.

These counters are protected by `capability_topology_lock`. `test/capability/lifecycle.c` covers their transitions, including pending calls, caller cancellation, channel cancellation, and active calls that finish after unpublication.

## Zero-grant lifecycle events

An object is eligible when it is still published and both `grant_count` and `active_calls` are zero. At most one event is pending for an eligibility epoch.

For a kernel provider, `cap_object_dispatch_events()` calls the lifecycle callback after releasing the topology lock. The callback can safely call `cap_object_destroy_if_unused()`.

For a userspace provider, dispatch appends the retained object to the channel's separate event queue and signals channel activity. `syscall_channel_event_recv()` prepares the event, copies it to userspace, then commits only if the object is still eligible. A new grant makes the queued event stale. A copy failure rolls the event back and requeues it when it is still current.

Explicit unpublication makes an event stale because eligibility requires the object to remain published. Channel destruction discards queued event references without delivering them.

`test/capability/lifecycle.c` covers stale suppression, regrant epochs, copy rollback, unpublication races, and event counts beyond the 16-entry request queue.

## Object removal

`cap_object_destroy_with_id()` removes the object table entry under the topology lock and removes every capability subtree that references the object. Removing an ancestor can therefore remove descendants that reference different derived objects.

Explicit userspace unpublication uses the same removal behavior. It invalidates grants immediately but does not abort an already admitted call. The call's reference keeps the object and endpoint alive until its terminal path.

`syscall_cap_unpublish()` requires endpoint ownership. Its unconditional form reports a missing object as a bad argument. Its conditional form reports unavailable when the object exists but is not unused, or when no matching unused object can be removed.

`cap_object_destroy_if_unused()` and `cap_object_unpublish_if_unused()` perform the zero-grant, zero-active-call check and table removal under one topology-lock critical section. They fail without mutation if a grant or call appears first.

Object removal unregisters routing metadata. Only a kernel object's final destruction callback releases the represented kernel resource. Userspace resource ownership remains with the provider.

Continue with [delegation, derivation, and revocation](delegation-and-revocation.md) and [concurrency and teardown](concurrency-and-teardown.md).
