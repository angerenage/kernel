# Userspace protocol implementation

Userspace protocols are typed conventions layered on synchronous capability calls. The kernel authenticates the caller, object, and rights, copies bounded request and response bytes, and manages call cancellation. Each userspace provider defines the meaning of those bytes and validates them independently.

There is no common userspace RPC framework. Protocol headers define C structures and operation numbers. Runtime libraries build and validate messages. Providers publish capability objects on channels and run protocol-specific dispatch loops.

This chapter covers the mechanisms shared across those implementations:

- [Message model and framing](message-model-and-framing.md) explains request metadata, native structure layouts, fixed and variable messages, size limits, and synchronous execution.
- [Authority and capability transfer](authority-and-capability-transfer.md) explains rights checks, identifiers in messages, temporary grants, returned capabilities, and object identity.
- [Server dispatch and object lifetime](server-dispatch-and-lifetimes.md) explains endpoint loops, object routing, activity signals, lifecycle events, and provider teardown.
- [Responses, errors, and client validation](responses-errors-and-validation.md) separates transport results from domain results and traces the validation performed by shared clients.
- [Discovery, versioning, and header organization](discovery-versioning-and-layout.md) explains how registry identities relate to protocol definitions and how build dependencies expose program-local interfaces.
- [Protocol families and test coverage](protocol-families-and-tests.md) maps the implemented interfaces to their headers, providers, consumers, and tests.

The kernel call state machine is documented in [channels and synchronous capability calls](../../core/capability/channels-and-calls.md). Service-specific semantics remain in the [registry](../registry/index.md), [program loader](../program-loading/index.md), [block](../block/index.md), [VFS](../vfs/index.md), and [input and terminal](../input-and-terminal/index.md) chapters.

## Implementation boundary

The shared ABI limits and authenticated request description are in `include/base/cap.h`. Userspace syscall wrappers are in `userspace/system/capability.c` and `userspace/system/channel.c`.

The common protocol structures are primarily in `userspace/include/protocol/` and `userspace/include/runtime/`. Some protocols live beside their provider under `userspace/programs/*/include/protocol/`. Their location affects build visibility, not the capability transport.

The structures are copied as native C object representations. The implementation does not serialize fields into an architecture-independent byte order or packed layout. Providers and clients are built for the same target ABI.
