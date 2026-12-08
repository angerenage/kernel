# Delegation, derivation, and revocation

Capability authority is represented by a forest of `struct capability` records. Tree mutations occur under `capability_topology_lock` in `core/capability.c`.

## Authorization

`cap_is_authorized()` accepts a caller when one of these conditions holds:

- the caller is the grant's direct target
- the caller owns the userspace endpoint that provides the routing object
- the caller is the target of any ancestor grant

Authorization through an ancestor does not recheck `CAP_DELEGATE`. That right controls creation and direct-child revocation. Once a child exists, the ancestor relationship itself authorizes its target to operate on the descendant.

`cap_object_acquire_for_use()` is the race-safe direct-use form. Under one topology-lock hold, it resolves the capability ID, checks authorization and required rights, finds the object, and adds an object reference. The result is therefore either a retained authorized object or a failure that occurred before the competing topology change.

`cap_object_begin_call()` provides the same linearization for calls and additionally requires `CAP_CALL`, increments `active_calls`, and snapshots the full rights mask.

`test/capability/authorization.c` covers direct, endpoint-owner, and ancestor authorization. The concurrent direct-use tests are in `test/capability/lifecycle.c`.

`syscall_cap_valid()` reveals validity only to the direct target. A live capability owned by another process is reported as invalid, which avoids using this query to enumerate foreign capability IDs. Ancestor and endpoint-owner authorization do not change that query's direct-target restriction.

## Ordinary delegation

The delegate syscall is `syscall_cap_delegate()` in `kernel/src/syscall/capability.c`.

1. It acquires the source grant and checks caller authorization.
2. It rejects rights outside the source's current mask.
3. It requires `CAP_DELEGATE`.
4. `cap_delegate_create()` repeats the publication and rights checks under the topology lock.
5. The new grant is attached as a child of the source.
6. If copying the new ID to userspace fails, the syscall destroys the new subtree.

The repeated core checks close the race between preliminary syscall validation and publication. The target process must still accept grants at the publication point.

Example: if process A has `CAP_READ | CAP_WRITE | CAP_DELEGATE` and delegates `CAP_READ` to B, A remains authorized for B's child through ancestry. B cannot delegate `CAP_WRITE` because the child never received it.

## Peer delegation

`CAP_DELEGATE_FLAG_PEER` changes the new parent from the source to the source's parent. It also requires `CAP_DELEGATE_PEER` on the source.

The new grant is therefore a sibling of the source. Revoking the source does not remove the peer. A peer created from a root has no parent and becomes an independent root. Tests for both cases and for the missing-right failure are in `test/capability/delegation.c` and `test/syscall/capability.c`.

## Derivation

The derive syscall creates a distinct userspace-provider object routed to the same endpoint as the base object. It is implemented by `syscall_cap_derive()`.

The base must resolve to a userspace object. Kernel objects have no endpoint and are rejected. The caller must be authorized, the new rights must be a subset of the base rights, and either the caller must own the endpoint or the base must contain `CAP_DERIVE`.

`cap_object_create()` creates or reuses the endpoint and provider-object-ID pair. `cap_create()` then attaches the new grant beneath the base even though the two grants refer to different routing objects. Destroying the base subtree therefore removes the derived grant. Destroying only the derived routing object removes branches that refer to that derived object.

The kernel does not ask the provider to create the resource and does not interpret the new `object_id`. The protocol and provider must arrange for that identifier to be meaningful. If the object already exists at the endpoint, derivation adds a grant to it rather than creating new provider state.

Kernel providers implement resource derivation inside their protocol handlers. For example, `memory_slice_handler()` in `kernel/src/capability/memory.c` creates a new `struct memory`, publishes a new kernel routing object, and uses the calling grant as its parent.

`test/syscall/capability_rollback.c` verifies that failed derived-ID copyout removes a newly created object but preserves an object that existed before the syscall.

## Rights reduction

`cap_remove_rights()` accepts only a nonzero subset of the selected grant's current rights. It clears those bits from the grant and every descendant, including descendants for other routing objects. A grant that reaches zero rights remains published and valid until dropped or revoked.

Managed kernel objects with a grant-change callback receive a synchronous callback for each grant whose mask changed. The topology mutation records the changed rights or removal while holding the topology lock, then releases it before invoking the callback. The callback can therefore enter capability-topology operations. A retained capability reference preserves a removed grant's identity for the callback, but does not restore its authority.

`test/capability/revocation.c` verifies descendant propagation and the continued validity of a zero-rights grant. `test/capability/lifecycle.c` verifies grant-change observations.

## Full revocation

`cap_destroy()` marks an entire subtree removed, detaches its root, removes records in postorder from the ID table, decrements each routing object's grant count, clears topology links, and releases table references. Retained records survive only as non-authorizing storage.

The revoke syscall has additional policy in `syscall_cap_revoke()`:

- A zero rights argument requests full subtree removal.
- A nonzero argument requests rights reduction.
- A caller with `CAP_REVOKE` can use either form on an authorized grant.
- The owner of a userspace provider endpoint can use either form without `CAP_REVOKE`.
- For a userspace object, a direct delegator can fully revoke its child without `CAP_REVOKE` when the live parent still targets that caller and contains `CAP_DELEGATE`.
- Kernel-provider grants have no endpoint-owner or direct-delegator exception. Both rights reduction and full revocation require `CAP_REVOKE`.

`test/syscall/capability.c` covers userspace direct-child revocation, independent peer grants, and both denied and permitted kernel-provider revocation.

## Dropping a handle

`syscall_cap_drop()` permits only the direct target to drop a grant. `cap_drop()` removes that one record but preserves its descendants.

If the removed grant has a parent, its children are spliced into that parent. If it is a root, each child becomes an independent root. This changes which ancestors remain authorized. It does not change child rights.

`cap_drop_for_process()` repeats this operation for every grant targeted at a terminating process. Grants delegated to other processes survive and are reparented around every removed node. `test/capability/delegation.c` includes an A to B to A to D chain showing that B and D survive cleanup of both A-targeted grants.

Continue with [capability objects and lifetimes](objects-and-lifetimes.md) or [channels and synchronous calls](channels-and-calls.md).
