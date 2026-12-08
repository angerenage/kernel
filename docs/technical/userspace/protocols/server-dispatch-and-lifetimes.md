# Server dispatch and object lifetime

A userspace provider creates a channel, publishes one or more objects on it, and receives calls from the channel owner process. The transport does not provide a common dispatcher or object table. Each service supplies both.

## Endpoint startup

A typical registry-visible service performs these steps:

1. Create an endpoint and its activity Signal with `channel_create()`.
2. Publish a service object to itself with rights broad enough for later delegation.
3. Advertise a restricted client view through the registry.
4. Enter the receive loop or start a dedicated server thread.

`advertise_loader()` and `loader_server_run()` in `userspace/programs/loader/src/server.c` implement this directly. `hid_input_server_create()` in `userspace/programs/hid_driver/src/input.c` creates the endpoint and state, spawns and detaches `run_server()`, then advertises the service.

Bootstrap services can receive their initial grant without registry discovery. `registry_server_run()` publishes the registry service to init and sends its capability through the startup readiness Signal.

## Drain and wait loop

The recurring endpoint loop is:

1. Repeatedly call `channel_recv()` until `received` is false.
2. Repeatedly call `channel_event_recv()` until no lifecycle event remains.
3. Wait on the channel activity Signal.
4. Repeat from the first step.

The order matters because the activity Signal is coalesced. It is only a notification that work may exist. It does not count requests or lifecycle events.

`registry_server_run()`, `loader_server_run()`, `run_server()` for input providers, `vfs_server_run()` in `userspace/programs/vfs/src/server.c`, and `fat32_server_run()` in `userspace/programs/fat32_driver/src/server.c` all use this model.

## Dispatch sequence

Provider dispatchers generally follow this order:

1. Require a complete operation header.
2. Check the endpoint object ID and resolve per-object state.
3. Check operation rights from `cap_request.rights`.
4. Copy the fixed request header when alignment or later blocking makes a local copy useful.
5. Validate the exact request shape, reserved fields, counts, and response capacity.
6. Perform the operation or prepare rollback state.
7. Call `channel_reply()` exactly once.
8. Reclaim temporary buffers and commit or roll back returned resources according to the reply result.

The loader shows service-object and per-object dispatch in one endpoint. Calls on object ID 1 accept only `LOAD`. Other IDs resolve through `find_loaded()` and accept `RUN` or `CANCEL` according to the loading state.

The registry has only one service object. It dispatches by operation and uses `cap_request.caller` to enforce advertisement ownership, watch ownership, and init-only grants.

## Request and response storage

`channel_recv()` copies the request into memory supplied by the provider. Many single-threaded servers use one static 8 KiB request buffer and do not receive the next request until the current call has replied. Input services allocate one request and one response buffer for their dedicated server thread.

A handler may use its provider buffer while it blocks because that server thread controls when the buffer is reused. A provider that hands work to another thread must copy any bytes needed after the receive loop reuses or frees the buffer.

Response buffers remain provider-owned. `channel_reply()` copies a successful payload to the caller before returning success to the provider. The provider may free or reuse its response storage after that call returns.

## Capability-controlled objects

Per-client and per-open objects often use capability lifetime as their external lifetime signal. The kernel enqueues `CHANNEL_EVENT_CAP_ZERO_GRANTS` after an object's last grant and active call have gone away. The event contains the provider object ID.

Providers use that event to reclaim their own state:

- the loader discards an abandoned prepared process after `cap_unpublish_if_unused()` confirms the loading object is unused
- VFS releases opened-node state through `handle_channel_event()`
- FAT32 releases opened nodes and sessions through `handle_event()`
- block providers release sessions and their provider-owned buffers

The event is asynchronous. A provider must resolve the object ID again and tolerate state that was already removed by an explicit terminal operation. Lifecycle event generation and active-call ordering are documented in [capability objects, grants, and lifetimes](../../core/capability/objects-and-lifetimes.md) and [concurrency and teardown](../../core/capability/concurrency-and-teardown.md).

Fixed service objects normally remain published for the process lifetime. Stateless providers may drain and ignore zero-grant events when no provider state is attached to client grants.

## Disappearance and cancellation

Destroying a channel unpublishes its endpoint objects and completes waiting calls with `SYSCALL_STATUS_UNAVAILABLE`. Process teardown destroys every channel owned by that process. A caller that terminates while a reply is being delivered also causes delivery to fail.

Providers treat a failed `channel_reply()` as a terminal call outcome. They cannot retry the same `call_id`. When the operation created a grant or unpublished an object before replying, the handler performs its protocol-specific cleanup before returning to the loop.

Clients retain no transparent route to a replacement provider. Registry-aware components must watch, reacquire, and rebuild any protocol state themselves.
