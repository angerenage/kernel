# Device model and construction

`struct dm_state`, `struct dm_device`, and `struct dm_builder` are declared in `userspace/programs/device_manager/src/device.h` and implemented in `device.c`.

## Device identity and topology

Every committed device receives a private monotonically increasing ID below `1 << 62`. That ID is also its provider object ID on the manager's channel. Builder IDs occupy a separate object-ID range beginning at `2 << 62`. IDs reset when the manager restarts and are not exposed as stable hardware identities.

A device contains:

- a UTF-8 name that is optional for roots and required for children
- one or more ordered compatible IDs
- immutable named properties in insertion order
- immutable named resource records in insertion order
- fixed parent, child, and sibling links
- the driver binding and generation that created it
- an optional binding for the driver selected to consume it
- a removal flag

Compatible order is significant. Providers place the most specific ID first. Child names identify direct children for removal, so commit requires a nonempty name that is unique among the parent's committed children. Root names remain optional because roots have no name-based removal operation.

Properties use lower-snake-case identifiers. Supported values are booleans, little-endian signed and unsigned integers, UTF-8 strings, opaque bytes, and arrays of those forms. `dm_builder_finish_property()` validates boolean values, UTF-8 encoding, string-array framing, and the declared element count before closing a property.

## Builder lifecycle

`device_builder_begin_root()` and `device_builder_begin_child()` in `userspace/programs/device_manager/lib/device.c` request a temporary nondelegable builder capability. `begin_builder()` in `server.c` allocates mutable state, publishes a `CAP_CALL` object directly to the caller, and returns the manager PID so resources can be delegated to it.

A builder accepts these state transitions:

1. Set the optional name at most once.
2. Add unique compatible IDs in provider order.
3. Add unique properties, either in one request or through begin, contiguous append, and finish calls.
4. Delegate and add unique named resources.
5. Commit when at least one compatible ID exists and no property remains active, or abort.

Only one property can be active. Chunk offsets must equal the number of bytes already appended. The single-request property operation validates the complete value before retaining it. Failure removes its allocated property and restores the builder so the same name can be retried. The multipart form keeps its active property until finish succeeds or the builder is aborted.

Each builder accounts at most 1 MiB of retained state. It also limits compatible IDs to 64, properties to 1024, and resources to 64. A dropped final builder grant produces a channel zero-grants event. `device_server_handle_event()` then unpublishes and aborts the abandoned builder.

## Commit and publication

`builder_commit()` in `userspace/programs/device_manager/src/server.c` performs a capability transaction around `dm_builder_commit()`:

1. Validate completeness, including child name presence and sibling uniqueness.
2. Unpublish the builder object so it cannot be used again.
3. Allocate and link an immutable `dm_device`, transferring metadata and resource ownership from the builder.
4. Publish the device object to the manager itself with `CAP_CALL | CAP_READ | CAP_MANAGE | CAP_DELEGATE`.
5. Reply successfully to the committing parser or driver.
6. Match a driver after the reply, except for roots still inside the initial parser phase.

Device publication failure removes the new leaf with `dm_device_rollback()`. Reply failure unpublishes and rolls it back as well. The caller therefore observes success before matching can synchronously invoke the registry, VFS, or loader.

Committed metadata has no update operation. A provider changes the topology by removing a child and committing a replacement.
