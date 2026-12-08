# Registry concurrency, cleanup, and tests

The registry server has one execution thread and calls every `registry_state_*()` function from its dispatch loop. The advertisement and watch lists therefore have no locks. Concurrent clients are serialized by the channel's 16-entry request queue and the order in which `channel_recv()` returns admitted calls.

## Record and capability lifetimes

Advertisement records own their registry-targeted service grants and private liveness objects published to their authenticated owners. Each watch owns its registry-targeted Signal grant and an equivalent liveness object. Successful withdrawal, replacement, or unwatch releases the corresponding resources before freeing the record. The registry process has no explicit shutdown traversal. Process teardown reclaims its address space and drops grants targeted at it.

Dropping an owner's liveness grant produces a zero-grants event on the registry channel. The server maps the event's object ID back to an advertisement or subscription, removes the liveness object, releases the retained service or Signal grant, and frees the record. Advertisement removal also notifies matching watches. Owner-exit cleanup is independent of provider-object destruction and does not require polling process IDs.

Already acquired service grants survive registry process exit because dropping the registry's intermediate grant reparents its descendants. Calls on the registry capability itself become unavailable when the registry channel closes.

Provider termination has no direct callback into registry state. For ordinary userspace service objects, final destruction of the provider's channel unregisters its capability object and invalidates the registry grant. The next advertise, withdraw, acquire, contains, enumerate, or browse operation calls `prune_dead_advertisements()`, removes the stale record, and notifies matching watches.

This cleanup is lazy. Between provider termination and endpoint destruction or the next prune, lookup may return a handle whose calls complete as unavailable.

## Failure and rollback boundaries

- Allocation failure leaves advertisement and watch lists unchanged.
- Advertisement, withdrawal, and unwatch changes are prepared before reply and committed only after reply acceptance.
- Replacement retains the old record and grant until acknowledgement commits the prepared replacement.
- Runtime advertise and watch helpers revoke their delegated child after an observed failure.
- Acquire and privileged grant revoke a new target grant if server reply fails.
- Reply rejection is logged, rolls back the prepared mutation, and does not terminate the server loop.
- Watch registration rolls back its liveness object and retained Signal grant when initial delivery or the reply fails.
- Later watch Signal failure retires the subscription and releases both watch resources.
- Enumeration and browsing publish output values only for protocol status `REGISTRY_STATUS_OK`.

## Capacity and scheduling limits

There is no explicit advertisement or watch quota. Both grow until heap allocation fails. Browse temporarily allocates a vector for every unique immediate child. Enumeration scans the advertisement list twice. Lookup, notification, pruning, and unwatch are linear. A stream of arriving requests can keep the drain loop busy before it reaches channel lifecycle events and the activity wait.

Names and paths have fixed ABI limits. Capability requests and responses inherit the 8 KiB IPC limit. The runtime rejects enumeration and browse pages that cannot fit in that response limit. The underlying channel admits 16 queued calls, so saturation fails later callers before registry dispatch.

The server consumes zero-grants events for private watch liveness objects. Events for the registry service object and unknown object IDs do not change registry state.

## Test coverage

There is no dedicated automated test for `userspace/programs/registry/` or `userspace/runtime/registry.c` in the current tree. The registry executable is compiled as part of the userspace build, and consumers exercise it only when a complete system image is run.

The primitives on which it depends have focused coverage. `test/capability/delegation.c` covers drop reparenting and peer delegation. `test/ipc/capability_queue.c` covers channel ordering and saturation. `test/capability/calls.c` and `test/syscall/capability.c` cover reply and cancellation states. `test/ipc/signal.c` covers remembered and coalesced Signal delivery. These tests do not verify registry naming, compatibility, conflict, watch, lazy cleanup, or reply-failure behavior.
