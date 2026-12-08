# Responses, errors, and client validation

Userspace calls have a kernel transport result and may also have a protocol-defined result. Protocol clients must know whether a successful transport response contains raw data, a domain status, or no payload.

## Transport result

`channel_reply()` accepts a bounded set of syscall statuses. An error reply carries no payload. For `SYSCALL_STATUS_OK`, the syscall result value returned to the caller is the delivered response byte count. `cap_call()` exposes that value through its optional `result_value` argument.

Common transport meanings are:

- `SYSCALL_STATUS_BAD_ARGUMENT` for malformed framing or an unsupported operation
- `SYSCALL_STATUS_DENIED` for insufficient operation rights
- `SYSCALL_STATUS_FAILED` for a provider or local execution failure without a more specific public status
- `SYSCALL_STATUS_UNAVAILABLE` when the provider, endpoint, caller, or required service state disappears

A transport failure does not provide trusted protocol response bytes.

## Implemented response conventions

The current protocols use several conventions.

| Convention | Examples | Client interpretation |
| --- | --- | --- |
| Raw or fixed payload on transport success | Blob, Stream, block, input, loader | Exact or bounded response size is part of the operation contract |
| Empty payload on transport success | block flush, input output update, loader cancel | Any successful nonempty response is rejected by clients that validate it |
| Domain status in every response | registry | Transport success delivers a registry status and operation fields |
| Common domain header followed by success data | filesystem and VFS | Errors contain only `filesystem_response_header`, successes use an operation-specific shape |
| Operation-specific domain status | device-manager catalog update | The response structure defines the operation result and metadata |

These conventions are not interchangeable. The kernel does not add a protocol envelope.

## Filesystem validation

`call_fixed()` in `userspace/runtime/filesystem.c` preserves both layers in `struct filesystem_call_result`.

1. A transport failure returns `FILESYSTEM_STATUS_NONE` with the syscall status.
2. A successful transport must contain a complete `filesystem_response_header`.
3. The reserved field must be zero and the status must be within the enum range.
4. A domain error must contain only that header.
5. A domain success must have the exact operation-specific size.

Variable reads and enumerations extend those checks. `filesystem_file_read()` bounds the payload by the requested capacity. `filesystem_directory_enumerate()` verifies returned counts, total, offset relationships, exact byte size, and every entry before copying entries to caller storage.

Malformed successful responses become `SYSCALL_STATUS_FAILED` locally. This classification reports that the client could not trust the provider response. It is not a status sent by the provider.

## Registry validation

`call_fixed()` in `userspace/runtime/registry.c` requires the exact fixed response size. It maps call failures and malformed lengths to `REGISTRY_STATUS_TRANSPORT_ERROR` while retaining the underlying syscall status.

Enumeration and browsing allocate a bounded variable response, then require a complete header, a returned count no larger than the request, and an exact encoded size. Only entries from a `REGISTRY_STATUS_OK` response are copied out.

The registry server reports semantic conditions such as conflict, missing service, denied privileged grant, and allocation failure through `enum registry_status`. Framing failures still use `SYSCALL_STATUS_BAD_ARGUMENT`.

## Payload-only clients

Other runtime helpers return only `syscall_status_t`:

- `blob_get_info()` requires one exact `blob_info_response`
- `blob_read()` chunks large intervals and requires every chunk to return its exact requested size
- `stream_read()` accepts any response size up to the request as a short read
- `stream_write()` requires one `stream_write_response`, bounds the accepted byte count, and rejects zero progress for a nonempty successful write
- input clients validate fixed metadata, paged counts, descriptor values, event ranges, reserved fields, and exact response sizes

Cleanup helpers can deliberately discard results. `block_buffer_release()` issues `BLOCK_OP_RELEASE_BUFFER` during local teardown and returns no status to its caller. This differs from `block_flush()`, which requires a successful empty response.

The client helper determines whether a short transfer is meaningful. Blob reads require completeness. Stream and filesystem reads expose short progress. Filesystem and Stream writes accept short positive progress.

## Local rejection and rollback

Client libraries validate pointers, capability IDs, paths, rights masks, entry counts, and message arithmetic before calling the kernel. Local argument errors use `SYSCALL_STATUS_BAD_ARGUMENT`. Temporary allocation failures normally use `SYSCALL_STATUS_FAILED`.

Any capability delegated before a call needs an explicit failure path. Registry advertisement and watch helpers revoke their temporary grant when the operation does not succeed. Provider-side returned grants follow the symmetric rule described in [authority and capability transfer](authority-and-capability-transfer.md).

There is no shared automatic retry policy. Helpers do not repeat failed calls, rediscover a provider, or assume an operation is idempotent. Callers decide whether a specific protocol state permits retry.
