# Kernel capability providers

Kernel-provided capabilities use the common grant topology and call admission logic, but route directly to C handlers in `kernel/src/capability/`. They do not use channels or pending-call records.

## Publication

`cap_object_create_kernel()`, `cap_object_create_kernel_managed()`, `cap_object_create_kernel_lifecycle()`, and `cap_object_create_kernel_observed()` progressively add cleanup and lifecycle callbacks to the same object record.

`cap_kernel_create()` in `kernel/src/capability/capability.c` publishes a simple object and root grant. If grant creation fails, it destroys the object only when this call created it. Existing deduplicated objects remain published.

Kernel objects are keyed by their handler and provider `object_id`. The identifier commonly encodes a stable kernel ID or a retained pointer. For example, process handlers store a PID, while memory handlers store a retained `struct memory` pointer converted to an integer.

When a pointer is used, the provider pairs publication with a final destruction callback. `memory_destroy()` releases the retained memory only after the routing object has been unpublished and every call, event, and direct-use reference has ended.

## Handler execution

`syscall_cap_call()` invokes a kernel handler synchronously on the caller's kernel stack. The `struct cap_request` contains kernel buffers and these authenticated fields:

- `caller`, the current process PID
- `cap_id`, the selected grant ID at admission
- `object_id`, the routing object's provider identifier
- `rights`, the admitted rights snapshot

Core requires `CAP_CALL` but does not interpret operation-specific rights. Each handler validates its request header and checks rights such as `CAP_READ`, `CAP_WRITE`, `CAP_MAP`, or `CAP_DESTROY`. Helpers `cap_kernel_response_fits()` and `cap_kernel_write_response()` validate and fill the kernel response buffer.

Handlers must acquire the represented resource when its own subsystem permits concurrent destruction. `process_handler()` acquires the target process by PID. Signal handlers acquire the signal by ID. A routing-object reference alone keeps routing metadata alive, not every resource named by `object_id` unless the provider established that ownership relationship.

The admitted `cap_id` can be revoked concurrently after call admission. A handler that needs it as a parent must reacquire it and handle failure. `memory_slice_handler()` does this and returns unavailable if the calling grant has disappeared.

## Managed lifecycle patterns

Kernel resource adapters use three recurring patterns:

- Zero-grant destruction. Memory and similar resources register an event handler that calls `cap_object_destroy_if_unused()`.
- Process cleanup. Mappings and other process-bound objects inspect a terminating PID and can request routing-object destruction.
- Grant observation. I/O port resources observe rights reduction and grant removal so process hardware permissions cannot outlive the authorizing grant.

Zero-grant callbacks run outside the topology lock and must recheck with the conditional destroy function. Process-cleanup callbacks run with a retained object reference but without the object-table lock. Grant-change callbacks run after the topology lock is released, using a retained change record, and may safely enter capability-topology operations.

The concrete adapters and their tests are under `kernel/src/capability/` and `test/kernel_capability/`.

The bootstrap directory and the smaller module, framebuffer, serial, and x86 I/O-port adapters are documented in [kernel resource providers](../../kernel/resources/index.md).

## Direct-use operations

Some syscalls operate on a kernel capability without packaging a `cap_call`. Signal operations and helper paths for memory, mappings, address spaces, and boot modules use `cap_object_acquire_for_use()`.

The adapter supplies required rights, receives a retained object and optional rights snapshot, then verifies that the object belongs to the expected provider. Typical checks require `endpoint == NULL`, the exact handler pointer, and a nonzero provider object ID. This prevents a userspace object or another kernel protocol from being confused with the expected resource type.

Direct use does not increment `active_calls`. The returned object reference still prevents final routing-object destruction. The adapter must separately retain the represented resource when its subsystem requires it, then release both references in the correct order.

`test/capability/lifecycle.c` verifies that direct use linearizes against drop and retains an unpublished managed object until release. Protocol-specific direct-use tests include `test/ipc/signal.c` and files under `test/kernel_capability/`.

## Difference from userspace providers

Kernel providers have a handler and no endpoint. Calls are synchronous and use temporary kernel response storage. A handler return completes the call directly.

Userspace providers have an endpoint and no handler. Calls create a pending record, enter a bounded queue, block the caller, and require a separately authenticated reply. Provider exit, caller exit, or channel closure can complete them as unavailable.

Kernel zero-grant events call a function. Userspace zero-grant events enter the channel lifecycle queue. Kernel final destruction can release the represented resource. Userspace object unpublication never destroys provider-owned state.

Both provider types use the same grant topology, authorization rules, rights snapshot, object reference count, grant count, and active-call admission rule.

## Current limitations

Kernel handlers execute in the caller's syscall context. A blocking handler blocks that caller thread and must obey the locking rules of the resource it invokes.

There is no protocol type tag in `struct cap_object`. Direct-use adapters identify types by handler pointer and endpoint shape. The `object_id` remains an untyped 64-bit provider value.

The common core does not enforce operation-specific meanings for rights beyond `CAP_CALL` at call admission. Those checks remain distributed across individual handlers and userspace protocols.

Return to the [capability and IPC implementation map](index.md) or continue with [concurrency and teardown](concurrency-and-teardown.md).
