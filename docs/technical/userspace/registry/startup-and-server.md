# Registry startup and server loop

The registry must start before programs that use the ordinary runtime discovery API. Init bootstraps it directly from the `registry.elf` boot module, without using an existing registry service.

## Bootstrap handshake

`bootstrap_launch_registry()` in `userspace/programs/init/src/launcher.c` performs the startup handshake:

1. Read init's authenticated PID with `process_self_info()`.
2. Create a temporary Signal and delegate only `CAP_SIGNAL` to the new process.
3. Launch `registry.elf` with init's PID as its only argument and the delegated Signal as its only application capability.
4. Wait synchronously on the local Signal.
5. Require the Signal sender to equal the PID returned for the launched registry process.
6. Store the capability ID from payload word zero in `init_state.registry_cap` and install it through `registry_set_capability()`.
7. Retain the registry process capability for the init supervisor.

`main()` in `userspace/programs/registry/src/main.c` validates this exact argument and capability shape. The authenticated Signal sender check prevents another process from completing init's handshake with an arbitrary capability ID.

## Publishing the registry

`registry_server_run()` in `userspace/programs/registry/src/server.c` creates one channel and its activity Signal. It publishes object ID `REGISTRY_SERVICE_OBJECT_ID` directly to the expected init PID with:

`CAP_CALL | CAP_DELEGATE | CAP_DELEGATE_PEER`

The returned grant already belongs to init. The registry sends its numeric ID through the ready Signal, then drops its temporary ready grant. Init uses peer delegation in `bootstrap_launch_internal()` to install an equivalent registry grant in each later process. These grants do not become children of init's registry handle, so dropping that handle does not revoke every program's access. `_start()` in `userspace/runtime/crt0.c` transfers the startup record's `registry_cap` into synchronized process-local registry state.

The registry process itself receives no registry capability during bootstrap. It owns the provider channel, its activity Signal, the in-memory records, and every capability delegated for an advertisement or watch.

## Request dispatch

The provider is single threaded. Its loop drains all pending `channel_recv()` requests, handles channel lifecycle events for owner-liveness objects, then blocks in `signal_wait()` on channel activity.

Each received `struct cap_request` must target the registry object, include `CAP_CALL`, and contain at least a `registry_request_header`. `dispatch_request()` then requires the exact request structure size and enough response capacity for the selected operation. Unknown operations and malformed framing receive `SYSCALL_STATUS_BAD_ARGUMENT` without a registry protocol response.

`CAP_CALL` is the only registry-capability right checked for ordinary operations. Advertisement ownership, withdrawal, and watch removal use the authenticated caller PID. `REGISTRY_OP_GRANT` adds an explicit caller-PID check against init.

Well-framed operations return transport status `SYSCALL_STATUS_OK` and place an `enum registry_status` in the response. `call_fixed()` in `userspace/runtime/registry.c` requires the response byte count to equal the fixed response size. Enumeration and browsing validate their variable response sizes separately.

## Synchronous call flow

A normal lookup follows the common userspace-provider path:

1. The client retains the installed registry capability, calls `cap_call()`, and blocks without holding the registry state lock.
2. The kernel queues a request containing authenticated caller PID, object ID, rights snapshot, and response capacity.
3. Registry activity wakes the server, which receives and dispatches the request.
4. The state operation may derive a service grant for the authenticated caller.
5. `channel_reply()` copies the response into the blocked caller and completes the call.

If reply fails after an acquire or privileged grant created a capability, `dispatch_request()` revokes that new capability.

A rejected `channel_reply()` is local to the completed request. The server logs the failure, performs operation-specific rollback, and continues draining the channel. Advertisement, withdrawal, and unwatch operations prepare their changes before the reply and commit them only after acknowledgement. Watch registration is retired when its reply is rejected. Client-side cleanup after a transport failure therefore cannot invalidate a committed mutation. The server exits only when channel receive, channel event receive, or activity wait can no longer maintain the loop.

The runtime caches the registry PID together with the capability ID that produced it. Replacing the registry capability waits for active calls, invalidates that cache, installs the new ID, and drops the displaced grant. Advertisement and watch setup retain the same registry instance from PID lookup through delegation and request completion, so replacement cannot mix two registry processes inside one operation.

Init monitors the registry process like its other supervised services. Registry exit clears init's installed capability and resets service readiness. After backoff, init launches a new registry, installs the replacement capability, and recreates its availability watches. The remaining supervised processes are terminated and restarted so their startup records contain the new registry grant and their services are advertised into the new registry state.
