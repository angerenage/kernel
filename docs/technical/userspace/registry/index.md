# Userspace service registry

The registry is a single-process userspace provider that maps service identities to delegated capabilities. It does not proxy service protocol calls. Discovery returns a new grant for the provider's capability, after which the client calls the provider directly.

The public registry protocol and runtime API are declared together in `userspace/include/runtime/registry.h`. `userspace/programs/registry/` implements the provider. `userspace/runtime/registry.c` implements the client helpers used by ordinary programs.

## Implementation map

- [Startup and server loop](startup-and-server.md) covers init bootstrap, registry publication, request dispatch, and synchronous replies.
- [Names, versions, and enumeration](names-versions-and-enumeration.md) defines service identity, compatibility matching, validation, ordering, and namespace browsing.
- [Advertisement and discovery](advertisement-and-discovery.md) follows capability delegation, replacement, acquisition, privileged grants, withdrawal, and client-handle lifetime.
- [Watches and availability changes](watches.md) covers Signal delegation, counters, notification matching, coalescing, and removal.
- [Concurrency, cleanup, and failure handling](concurrency-and-cleanup.md) records serialization, process-exit behavior, rollback boundaries, capacity limits, and test coverage.

## Boundaries

The registry stores names, version metadata, owner process IDs, and capability IDs. It does not interpret the advertised protocol or monitor successful protocol operations. Protocol request and response formats remain owned by each service.

The capability tree and synchronous channel-call mechanisms are documented in [capability and IPC](../../core/capability/index.md). Signal behavior used by watches is documented in [Signals and userspace upcalls](../../core/signals/index.md). The architectural role of discovery is described in [service and device discovery](../../../architecture/service-discovery.md).
