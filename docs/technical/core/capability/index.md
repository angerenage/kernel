# Capability and IPC implementation

The capability subsystem combines authority topology, provider routing, synchronous calls, and process cleanup. These mechanisms share identifiers and lifecycle rules, but they use different records and synchronization.

## Implementation map

- [Capability objects and lifetimes](objects-and-lifetimes.md) describes provider routing records, grants, publication, references, lifecycle events, and object removal.
- [Delegation, derivation, and revocation](delegation-and-revocation.md) describes authorization, rights, topology changes, dropping, and the exact syscall policy.
- [Channels and synchronous calls](channels-and-calls.md) follows kernel and userspace calls from validation through reply or cancellation.
- [Concurrency and teardown](concurrency-and-teardown.md) collects the locking, state transitions, process cleanup, rollback, and race invariants.
- [Kernel capability providers](kernel-providers.md) explains synchronous handlers, managed resources, direct-use paths, and their differences from userspace providers.

## State-bearing records and request descriptions

The implementation uses four independently managed records and a request description:

- `struct cap_object` routes an object identifier to a userspace endpoint or kernel handler.
- `struct capability` grants rights to one target process and links into an authority tree.
- `struct channel` owns the bounded request queue for one provider process.
- `struct cap_pending_call` retains one admitted call to a userspace provider until reply or cancellation.
- `struct cap_request` is a request description copied by value into the channel queue. It is not independently published or reference-counted. Kernel handlers receive a fully kernel-resident instance. Userspace receives a copied description whose request pointer names the provider's own buffer.

Global capability IDs, object IDs, channel IDs, and call IDs are separate namespaces. A numeric capability ID conveys no authority by itself. Each operation resolves it through kernel state and checks the current caller.

## Guarantees and boundaries

Grant and object publication changes are serialized by `capability_topology_lock` in `core/capability.c`. A successful call admission retains the routing object and snapshots the grant rights. Later revocation prevents new use but does not retract the admitted operation.

The kernel authenticates caller PID, selected grant, rights snapshot, object ID, and call ID. It does not validate provider protocol data beyond buffer and transport rules. Userspace providers must validate request formats and operation-specific rights.

The public limits in `include/base/cap.h` are an 8 KiB request, an 8 KiB response, and 16 queued requests per channel. Lifecycle events use a separate linked queue and do not consume request slots.

The conceptual authority model remains in [the capability model](../../../architecture/capability-model.md). The pages in this section describe only the current implementation.
