# Advertisement and service discovery

An advertisement is a `struct registry_advertisement` in `userspace/programs/registry/src/registry.c`. It stores a copied selector, minor version, authenticated owner PID, a capability grant targeted at the registry process, a private liveness object ID, a client-rights mask, and the next list pointer.

## Advertising a service

`registry_advertise_with_rights()` in `userspace/runtime/registry.c` performs these steps:

1. Require nonzero client rights and registry rights containing both the client mask and `CAP_DELEGATE`.
2. Obtain the registry PID through `REGISTRY_OP_GET_INFO`, or use the process-local cached result.
3. Delegate the service capability to that PID with the requested registry rights.
4. Send `REGISTRY_OP_ADVERTISE` with the delegated capability ID and public client-rights mask.
5. Revoke the delegated child if the transport or protocol operation fails.

`registry_advertise()` uses `client_rights | CAP_DELEGATE` as the registry rights. Providers that need the registry to retain broader authority use the explicit form. The terminal service, for example, retains `CAP_MANAGE` in the registry grant while advertising a smaller client mask.

The server takes ownership from `cap_request.caller`, not from request data. `registry_state_advertise_prepare()` verifies that the capability is valid for the registry process. It also performs a temporary delegation back to the registry with the advertised client mask. This requires the retained grant to hold `CAP_DELEGATE` and every advertised client right. The temporary grant is dropped before state changes. Invalid or insufficient grants are rejected instead of creating records that later acquisition cannot use. A new selector also receives a private non-callable liveness object published to the authenticated owner.

An existing selector owned by another PID returns `REGISTRY_STATUS_CONFLICT`. The same owner may replace its record. An exact repeat of minor version, capability ID, and rights is idempotent. A change remains detached from the advertisement list until the response is accepted by `channel_reply()`. Acknowledgement commits the prepared record, retains the existing owner-liveness object during replacement, releases a displaced service grant, and notifies watches. Reply rejection discards the prepared record and leaves the prior advertisement unchanged.

## Acquiring a service

`registry_state_acquire()` validates the query and service name, removes invalid advertisements, then finds the named compatible record. `grant_advertisement()` delegates exactly `client_rights` from the registry-held grant to the authenticated caller.

The returned `registry_service_handle` contains:

- selector, minor version, and advertised rights
- the PID that originally advertised the record
- the new capability ID targeted at the caller

The owner PID is metadata. It is not revalidated during acquisition and does not keep the provider process alive. The capability routes directly to the advertised object, so later service calls do not pass through the registry.

If the reply cannot be delivered, the server revokes the newly created client grant. A successful caller owns the grant and must drop or revoke it according to the service protocol.

## Privileged grants

`REGISTRY_OP_GRANT` delegates a named service directly to an arbitrary target PID. `dispatch_request()` permits it only when the authenticated caller equals the init PID supplied at registry startup.

Unlike ordinary acquire, `registry_state_grant()` does not clamp requested rights to `client_rights`. The kernel still requires the request to be a subset of the broader grant retained by the registry. Init uses this operation when placing service capabilities into a new process rather than first acquiring them for itself.

## Withdrawal and existing clients

Withdrawal preparation requires the exact selector and the authenticated owner PID. Another process receives `REGISTRY_STATUS_DENIED` even if it holds authority over the same service object. An acknowledged response drops the registry-held grant, removes the liveness object and record, notifies watches, and frees the record. Reply rejection leaves the advertisement in place.

When an owner exits, its private liveness grant reaches zero and produces a registry channel event. The server removes the matching advertisement, drops its retained service grant, and notifies watches. This owner cleanup does not depend on the service capability becoming invalid, so advertisements of kernel objects cannot outlive their logical provider.

Dropping the registry grant does not revoke grants already delegated to clients. Core capability removal reparents descendants around a dropped node. Replacement has the same property. Withdrawal and replacement therefore stop new discovery but do not invalidate existing service handles. A provider that needs revocation must use the capability system directly.
