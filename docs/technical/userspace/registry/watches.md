# Registry watches and availability changes

A watch is a `struct registry_state_watch` owned by the registry process. It stores a monotonically assigned subscription ID, authenticated owner PID, copied protocol query, delegated Signal capability, private liveness object ID, counter, and next pointer.

## Registration

`registry_watch()` in `userspace/runtime/registry.c` obtains the registry PID and delegates exactly `CAP_SIGNAL` from the caller's Signal capability. It sends that delegated ID with `REGISTRY_OP_WATCH` and revokes it if the operation fails.

`registry_state_watch()` validates the query and verifies that the Signal grant is valid for the registry process. It allocates a record with counter 1 and publishes a private liveness object to the authenticated owner. The liveness object has no call right and receives an internal object ID shared with the advertisement liveness allocator. The registry then links the record and immediately sends a coalesced Signal carrying the counter in payload word zero. Only successful initial delivery publishes the subscription ID and counter to the caller. Failure removes the liveness object, drops the registry's Signal grant, and frees the record.

A rejected registration reply performs the same cleanup because the client did not receive the subscription ID needed to remove the watch. Unwatch uses the complementary boundary. It validates and locates the record before replying, then removes it only after the response is accepted.

The initial notification gives the client a remembered wakeup even when no advertisement currently matches. Consumers rescan after receiving it instead of treating the Signal itself as an advertisement description.

## Change notification

`notify_watches()` runs after advertisement insertion, replacement, withdrawal, or lazy removal of an invalid advertisement. A watch matches when its query is compatible with either the old or new record. Replacement therefore produces one notification when a service enters, leaves, or remains inside the query's compatibility set.

For each matching watch, the function calculates the next counter, maps wrap from zero back to one, and calls `signal_send()` with `SIGNAL_SEND_FLAG_COALESCE`. Payload words one through three are zero. Signal sender authentication identifies the registry process. The counter is committed only after delivery succeeds. A delivery failure retires the watch, drops its Signal grant when possible, and prevents later changes from repeatedly targeting a broken subscription.

The counter describes registry changes observed by that subscription. It is not the advertisement count. Signal remembered-value and coalescing behavior can preserve the latest counter, but the registry does not guarantee one handler invocation for every change. Clients must rescan registry state.

The input manager uses this model in `userspace/programs/input_manager/src/input_manager.c`. It marks registry state dirty on a watch notification, enumerates compatible input services, and verifies acquired owner and service metadata before retaining a source. Init and the keyboard controller use equivalent wake-and-rescan flows.

## Removal and invalid grants

`registry_state_unwatch()` looks up the subscription ID, requires the authenticated owner PID, removes the liveness object, drops the registry's Signal grant, unlinks the record, and frees it. Missing IDs return `REGISTRY_STATUS_NOT_FOUND`. Another owner receives `REGISTRY_STATUS_DENIED`.

Process teardown drops every capability targeted at the exiting process. When a watch loses its private liveness grant, the registry channel receives a zero-grants event and removes the corresponding record without waiting for another registry change. Notification still calls `cap_valid()` for every retained Signal grant. An invalid grant uses the same retirement path as owner exit and failed delivery.

Subscription IDs and liveness object IDs are never reused. Watch creation stops when either ID space is exhausted. Individual counters wrap from `UINT64_MAX` to 1, so they are not permanent unique revisions.
