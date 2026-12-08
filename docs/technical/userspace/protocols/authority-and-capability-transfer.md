# Authority and capability transfer

Capability IDs carried in protocol structures are data. The kernel accepts their authority only after an explicit publication, delegation, or derivation operation has created a grant for the process that will use them.

This produces two distinct protocol patterns:

- a caller delegates a capability to a provider, then sends the provider-owned ID in a request
- a provider creates or delegates a capability to the caller, then returns the caller-owned ID in a response

The conceptual distinction is described in the [capability model](../../../architecture/capability-model.md). Grant topology and exact lifetime semantics are documented in [delegation, derivation, and revocation](../../core/capability/delegation-and-revocation.md).

## Operation authorization

The kernel requires `CAP_CALL` to admit a capability call. The provider receives the full admitted rights mask and enforces operation-specific rights.

`dispatch()` in `userspace/programs/hid_driver/src/input.c` requires `CAP_READ` for metadata, events, descriptors, and the event Signal. It requires `CAP_WRITE` for `INPUT_OP_SET_OUTPUTS`. Filesystem providers apply `CAP_READ` to information, reads, opens, and enumeration, and `CAP_WRITE` to mutations. VFS reserves `CAP_MANAGE` for mount operations.

Providers compare required bits with `cap_request.rights`. A rights field supplied inside the payload has a different role. For example, `filesystem_directory_open_request.rights` asks the provider to restrict the returned child grant. It does not authorize the open itself.

## Caller-to-provider transfer

The registry advertisement path is the clearest complete example. `registry_advertise_with_rights()` in `userspace/runtime/registry.c`:

1. Calls `REGISTRY_OP_GET_INFO` to obtain the registry process ID.
2. Delegates the service capability to that process with the requested registry rights.
3. Places the delegated ID and the narrower client rights in `registry_advertise_request`.
4. Calls the registry service.
5. Fully revokes the delegated grant if the call or advertisement fails.

On success, the registry retains the grant and uses its `CAP_DELEGATE` right to create client grants. Withdrawal or owner cleanup later revokes the retained capability. Registry watches use the same sequence with a Signal grant restricted to `CAP_SIGNAL`.

Other protocols establish the target process through their bootstrap or discovery path. `LOADER_V1_OP_LOAD` expects `file_cap` to identify a file grant already delegated to the loader. `VFS_OP_MOUNT` expects `root_capability` to identify a raw-directory grant already owned by the VFS. Sending the caller's original ID without delegation does not transfer access.

## Provider-to-caller transfer

For returned capabilities, the provider uses the authenticated `cap_request.caller` as the target. `dispatch_acquire_signal()` in `userspace/programs/hid_driver/src/input.c` delegates the retained event Signal to that process with exactly `CAP_WAIT`, then returns the new ID.

The loader's `handle_load()` publishes a new loading object directly to the caller. `handle_run()` later delegates process and thread capabilities to the same authenticated process. Filesystem providers publish or delegate opened-node capabilities with `CAP_CALL` plus only the requested and permitted node rights.

The grant must exist before the response is delivered. If `channel_reply()` fails, the recipient may not have learned the ID even though the grant was created. Providers that return capabilities therefore roll back the new grant or object. The input provider calls `cap_revoke()` after a failed Signal reply. The registry does the same for failed acquire and grant replies. The loader unpublishes and destroys a newly prepared load after a failed reply.

## Object IDs and capability IDs

An endpoint can represent many provider objects. `cap_publish()` associates a provider-chosen `object_id` with a grant. Calls deliver that object ID independently of the grant's global `cap_id`.

Common object strategies include:

- a fixed service object ID such as `REGISTRY_SERVICE_OBJECT_ID` or `LOADER_SERVICE_OBJECT_ID`
- an allocated integer for a session, opened node, or transfer buffer
- a provider pointer converted to an integer, as used by `loaded_object_id()` in the loader

The provider owns the object-ID namespace and must reject IDs that do not resolve to live state. A capability ID may disappear after call admission. The delivered object ID and retained call state remain sufficient to finish that operation.

## Restrictions and derived views

Some protocols create capabilities that represent less authority than their parent.

- Filesystem and VFS open operations intersect requested child rights with provider policy and the authority held by the calling directory grant.
- `BLOCK_OP_SLICE` returns a provider-enforced block root with a translated and bounded range.
- Registry acquisition delegates only the advertisement's declared client rights.

These restrictions are implemented by the provider's object state and the rights on the returned grant. The kernel does not infer filesystem paths, block ranges, service versions, or protocol-specific access rules from the messages.
