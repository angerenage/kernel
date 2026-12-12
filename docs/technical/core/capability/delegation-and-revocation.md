# Delegation, derivation, and revocation

Capability authority is represented by a forest of `struct capability` records. Tree mutations occur under `capability_topology_lock` in `core/capability.c`. An edge between different routing objects is a lifetime dependency, while delegation between grants on one object also transfers authority. The `lifetime_only` field preserves this distinction when a grant is dropped.

## Authorization

`cap_is_authorized()` accepts a caller when one of these conditions holds:

- the caller is the grant's direct target
- the caller owns the userspace endpoint that provides the routing object
- the caller is the target of an ancestor grant reachable exclusively through delegation edges

Authorization through an ancestor does not recheck `CAP_DELEGATE`. That right controls creation and direct-child revocation. Once a delegated child exists, delegation ancestry authorizes its ancestor targets to operate on the descendant. A lifetime-only edge terminates this walk, even if a later ancestor refers to the same routing object.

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

The new grant is therefore a sibling of the source. Revoking the source does not remove the peer. A peer inherits the source grant's parent-edge kind, a lifetime-only dependency cannot become a delegation edge. A peer created from a root has no parent and becomes an independent root. Tests for both cases and for the missing-right failure are in `test/capability/delegation.c` and `test/syscall/capability.c`.

## Derivation

Derivation uses the same publication operation as a root grant: `syscall_cap_create()` (userspace `cap_publish()`). Its sixth syscall argument is the optional parent grant ID, or `CAP_ID_INVALID` for a root. The wrapper takes the parent immediately before the output pointer.

The base may refer to a kernel or userspace object. The caller must be authorized to use the base, the base must contain `CAP_DERIVE`, and the caller must own the destination endpoint. Ownership of the base endpoint does not waive `CAP_DERIVE`. Derivation onto the very same routing object is rejected, ordinary delegation is used for that case.

`cap_object_create()` creates or reuses the destination endpoint and provider-object-ID pair. `cap_publish_create()` rechecks the base authorization, `CAP_DERIVE`, object identity and destination ownership under the topology lock before publishing the child. Its rights mask is independent of the base mask. The link carries only lifetime dependency: destroying the base subtree removes the derived grant, but reducing its rights does not alter the derived grant. Destroying only the derived routing object removes branches that refer to that derived object.

The kernel does not ask the provider to create the resource and does not interpret the new `object_id`. The protocol and provider must arrange for that identifier to be meaningful. A provider cannot use derivation to publish an object on an endpoint owned by another process. If the object already exists at the endpoint, derivation adds a grant to it rather than creating new provider state.

Kernel providers implement resource derivation inside their protocol handlers. For example, `memory_slice_handler()` in `kernel/src/capability/memory.c` creates a new `struct memory`, publishes a new kernel routing object, and uses the calling grant as its parent. Kernel providers remain responsible for their own resource-specific attenuation checks.

`test/syscall/capability_rollback.c` verifies that failed derived-ID copyout removes a newly created unused object but preserves an object that existed before the syscall. It also covers derivation across providers, destination ownership and derivation from a kernel grant.

## Rights reduction

`cap_remove_rights()` accepts only a nonzero subset of the selected grant's current rights. It clears those bits from the grant and descendants reachable only through delegation edges. Traversal stops at every lifetime-only edge and does not enter that branch. A grant that reaches zero rights remains published and valid until dropped or revoked.

Managed kernel objects with a grant-change callback receive a synchronous callback for each grant whose mask changed. The topology mutation records the changed rights or removal while holding the topology lock, then releases it before invoking the callback. The callback can therefore enter capability-topology operations. A retained capability reference preserves a removed grant's identity for the callback, but does not restore its authority.

`test/capability/revocation.c` verifies descendant propagation and the continued validity of a zero-rights grant. `test/capability/lifecycle.c` verifies grant-change observations.

## Full revocation

`cap_destroy()` marks an entire subtree removed, detaches its root, removes records in postorder from the ID table, decrements each routing object's grant count, clears topology links, and releases table references. Retained records survive only as non-authorizing storage.

The revoke syscall has additional policy in `syscall_cap_revoke()`:

- A zero rights argument requests full subtree removal. For this operation only, `cap_is_authorized_for_revocation()` also accepts ancestor targets across lifetime-only edges. The existing revocation-right checks still apply.
- A nonzero argument requests rights reduction and uses ordinary, delegation-only authorization.
- A caller with `CAP_REVOKE` can use either form on an authorized grant.
- The owner of a userspace provider endpoint can use either form without `CAP_REVOKE`.
- For either a kernel or a userspace object, a direct delegator can fully revoke its delegated child without `CAP_REVOKE` when the live parent still targets that caller and contains `CAP_DELEGATE`. A lifetime-only edge does not qualify for this exception.
- Kernel-provider grants have no endpoint-owner exception. Rights reduction and full revocation outside the direct-delegator exception still require `CAP_REVOKE`.

`test/syscall/capability.c` covers direct-child revocation for both provider kinds, independent peer grants, lifetime-only boundaries, and both denied and permitted kernel-provider revocation.

## Dropping a handle

`syscall_cap_drop()` permits only the direct target to drop a grant. `cap_drop()` removes that one record but preserves its descendants.

If the removed grant has a parent, its children are spliced into that parent. If it is a root, each child becomes an independent root. When a child is reparented, the new edge is lifetime-only if either of the original edges was lifetime-only. This prevents a path through a different object from becoming a delegation path if an intermediate grant is dropped. Child rights do not change.

`cap_drop_for_process()` repeats this operation for every grant targeted at a terminating process. Grants delegated to other processes survive and are reparented around every removed node. `test/capability/delegation.c` includes an A to B to A to D chain showing that B and D survive cleanup of both A-targeted grants.

Continue with [capability objects and lifetimes](objects-and-lifetimes.md) or [channels and synchronous calls](channels-and-calls.md).
