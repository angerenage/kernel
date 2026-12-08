# Protocol client conventions

The higher-level clients in `userspace/runtime/` and program-specific libraries all send synchronous capability calls. They share patterns, but there is no generic request dispatcher enforcing them. Each implementation must validate its own request, response, rights, and cleanup rules.

## Transport and protocol results

Kernel call completion is reported as `syscall_status_t`. Many userspace protocols also carry a service-defined status in the response. Clients such as the registry and filesystem preserve both:

- `struct registry_call_result` contains registry status and transport status
- `struct filesystem_call_result` contains filesystem status and transport status

A transport failure means no trusted protocol response was received. A protocol error means the capability call completed and the provider returned a well-formed rejection. Callers commonly need both tests.

Other clients use only transport status. Blob operations, for example, treat an unexpected successful response size as `SYSCALL_STATUS_FAILED`. This is a local malformed-response classification, not a kernel error report.

## Fixed responses

`call_fixed()` in `userspace/runtime/registry.c` requires the response count to equal the fixed response structure size. The filesystem `call_fixed()` in `userspace/runtime/filesystem.c` is stricter about its status header:

1. Require at least a complete header.
2. Validate the reserved field and status range.
3. Require an error response to contain only the header.
4. Require a success response to have the operation's exact size.

This protects callers from interpreting truncated, oversized, or status-dependent response layouts incorrectly.

## Variable messages and limits

Variable request builders check the capability message limits before allocating. `filesystem_file_write()` and `stream_write()` clamp one operation to the largest payload that fits `CAP_MAX_REQUEST_SIZE`. Reads clamp response capacity to `CAP_MAX_RESPONSE_SIZE`.

`blob_read()` differs by looping until the entire requested interval has been read. Every chunk must return its exact requested size. `stream_read()` and filesystem reads perform one bounded operation and expose a short result to the caller.

Enumeration clients allocate enough temporary storage for the requested bounded entry count, validate returned counts against capacity and total, validate the exact encoded byte length, then copy entries to caller storage. The filesystem client also validates every returned directory entry before copying any of them.

Temporary request and response buffers are freed on every local and transport failure in the reviewed clients. Allocation failure is normally represented as `SYSCALL_STATUS_FAILED`, sometimes paired with a protocol-specific no-memory status.

## Temporary capability grants

Some protocols require a grant owned by the server process. `registry_advertise_with_rights()` first obtains the registry PID, delegates the service capability to that PID, then sends the delegated ID in `REGISTRY_OP_ADVERTISE`. `registry_watch()` uses the same sequence for a Signal grant.

If delegation or the registry call fails, the helper revokes the temporary grant. On success the registry owns the grant and later withdrawal, unwatch, or process cleanup controls its lifetime. The client intentionally loses the delegated ID after successful transfer.

Service-specific ownership after transfer is documented in [advertisement and discovery](../registry/advertisement-and-discovery.md) and [registry watches](../registry/watches.md).

## Output and retry boundaries

No shared client retries an interrupted call, reconnects after provider loss, or discovers a replacement capability automatically. Registry-aware components implement their own watches and reacquisition. A direct file, Stream, or service grant remains tied to its original provider.

The server-side framing and capability lifetime rules belong to the relevant service chapter. The underlying synchronous-call state machine is documented in [channels and calls](../../core/capability/channels-and-calls.md).

The common provider-side patterns, protocol header organization, and interface inventory are documented in [userspace protocol implementation](../protocols/index.md).
