# Serial and x86 I/O ports

## Serial capability

`kernel/src/capability/serial.c` creates one kernel object with no operation header. The complete capability request is treated as the byte payload.

The handler requires `CAP_WRITE`, rejects a null or empty request, and enforces `CAP_MAX_REQUEST_SIZE`. It calls `hal_serial_write()` synchronously and returns success only when the complete range is transmitted. An unavailable console, normal-writer contention, emergency takeover, or transmitter timeout returns `SYSCALL_STATUS_UNAVAILABLE`.

The root grant has `CAP_WRITE | CAP_CALL | CAP_DELEGATE | CAP_DELEGATE_PEER`. Init wraps it in a userspace Stream through `userspace/programs/init/src/serial_stream.c`, which lets ordinary early programs use the common write protocol without receiving the raw kernel capability.

The capability object has no per-caller state and no explicit teardown. Its lifetime is the kernel lifetime. The aggregate directory exposes it only when the object exists and the HAL has published an initialized console. Architecture discovery and normal versus emergency output are documented in [serial console](../../hal/support/serial-console.md).

## I/O-port resource objects

I/O ports exist only on x86_64. `kernel/src/capability/io_port.c` creates a static root resource for the half-open range `[0, 65536)`. Each derived resource is a heap-allocated `struct io_port_resource` containing a base, count, and root flag.

The root rights are `CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DERIVE | CAP_DELEGATE`. `IO_PORT_OP_DERIVE` requires `CAP_DERIVE`, a nonempty contained subrange, and a requested rights mask contained in the calling grant. The child must retain `CAP_CALL`.

The child capability is linked to the calling grant as its derivation parent. If reply publication fails, the new child grant is destroyed. When the last grant disappears, the observed object conditionally unpublishes itself and its finalizer frees the nonroot resource.

## Direct port access

`IO_PORT_OP_READ` and `IO_PORT_OP_WRITE` accept widths of 8, 16, or 32 bits. `access_valid()` verifies that the complete access lies inside both the resource and the architectural 16-bit port space.

Reads require `CAP_READ` and return a zero-extended 32-bit value. Writes require `CAP_WRITE` and truncate the supplied value to the selected width. The implementation calls `io_read8()`, `io_read16()`, `io_read32()`, or their write counterparts from `include/base/io_port.h`.

These operations execute in the caller's syscall context. They do not require mapping the range into userspace.

## Process permission mapping

`IO_PORT_OP_MAP` requires `CAP_MAP` and requires the admitted grant to target the caller. `io_port_map()` in `core/io_port.c` adds one `struct io_port_mapping` to the process. A mapping records the authorizing grant ID and its complete port interval.

The process owns a lazily allocated `struct io_port_state` containing:

- the mapping list
- a complete x86 TSS I/O bitmap
- a nonzero generation used by the per-CPU selection cache

Overlapping ranges from different capabilities are allowed. Mapping the same capability twice is rejected. Each successful addition clears the represented bits in the deny-all bitmap and increments the generation.

`IO_PORT_OP_UNMAP` removes the record for that grant. When other mappings remain, the bitmap is rebuilt from the list so overlapping authority is preserved. When the last mapping disappears, the state detaches from the process and is freed.

## Revocation and execution transition

The capability object observes every grant change. Removing a grant or removing its `CAP_MAP` right schedules a retained change record. Capability topology mutation finishes before that record calls `io_port_unmap_capability()` for the affected process and grant. Retaining the removed record preserves its immutable identity but does not restore it to the live capability table or extend its authority. Process destruction calls `io_port_process_deinit()` to remove all mappings.

Every removal invalidates loaded permissions on all online x86 CPUs. The current CPU loads a deny-all TSS state. Other interrupt-ready CPUs receive the dedicated I/O-port invalidation vector and acknowledge a generation after loading deny-all state.

A hardware thread context switch first calls `hal_io_port_bitmap_context_switch()` to deny all ports. Immediately before a userspace return, `core_finalize_user_return()` calls `io_port_process_load()`. The HAL copies the process bitmap into the current CPU's TSS only when its pointer and generation differ from the cached selection.

This ordering ensures that a kernel context switch never inherits the outgoing process's port permissions and that userspace receives only its current capability-backed union. The architecture details are documented in [I/O-port permissions and halt](../../hal/support/io-ports-and-halt.md).
