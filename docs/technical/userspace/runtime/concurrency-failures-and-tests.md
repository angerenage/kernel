# Runtime concurrency, failures, and tests

The runtime has no central process lock. Each subsystem protects its own mutable data.

## Synchronization map

| State | Protection | Scope |
|---|---|---|
| allocator blocks and free list | `userspace_heap_locked` | whole process heap |
| startup heap cursor | `userspace_heap_state_locked` | initial mapped interval |
| registry capability and PID cache | registry state lock, replacement flag, and active users | whole process |
| working-directory capability | working-directory state lock | whole process |
| standard Stream capabilities | standard-Stream state lock, replacement flag, and active users | whole process |
| dynamically opened `FILE` lifetime | open-file registry lock and active-operation count | whole process |
| one `FILE` offset and flags | `FILE.locked` | one stream object |
| latest diagnostic | `runtime_diagnostic_locked` | one process-wide diagnostic |
| trace label ID | atomic load and compare-exchange | one static label |

Capability calls can block after wrapper validation. Heap growth avoids holding the allocator metadata lock across allocator and AddressSpace calls. Registry calls and standard Stream I/O retain the selected capability without holding their state locks across a provider call. Replacement blocks new users, waits for retained users to finish, installs the new IDs, then drops grants that are no longer present. Registry advertisement and watch setup retain one registry instance across PID lookup, delegation, and the final provider call.

A `FILE` operation retains its object before waiting for the per-file lock. It holds that lock across Stream or filesystem calls, so a blocked provider also blocks every other operation on that `FILE`. Closing rejects new operations and waits for retained operations without holding either lock.

The runtime does not define a lock order spanning `FILE`, allocator, provider, and application locks. Formatting under an application-held lock may allocate and perform a synchronous write. Applications and service implementations must avoid cycles involving those calls.

## Provider disappearance and interruption

System and protocol wrappers return the kernel's transport status. They do not convert interruption into partial success or automatically resume a call. Higher layers must decide whether retry is safe for that operation.

When a provider process or channel disappears, existing calls and grants fail according to the capability subsystem. Runtime clients do not rewrite or invalidate their stored numeric capability IDs. Later calls continue to use the old ID until the caller replaces or drops it.

For multi-call operations, earlier effects remain visible. `blob_read()` can fill earlier chunks before a later chunk fails. `display_write()` and `fwrite()` can transfer a prefix before error. The helpers return failure or a short element count, but they cannot roll back provider-visible I/O.

## Diagnostics

Debug builds define `RUNTIME_DIAGNOSTICS` in `userspace/meson.build`. Wrapper macros then store the most recent diagnostic in `userspace/runtime/diagnostic.c`. Release builds compile the macros to no-ops and `runtime_diagnostic_get()` always returns null.

The diagnostic is process-global, not thread-local. A spin lock makes replacement and snapshotting atomic, but another thread can replace the value at any time. Successful calls do not clear an older failure. `runtime_diagnostic_get()` allocates a formatted copy that the caller must free.

The stored function, message, and value-name pointers are not copied. The provided macros use static strings. Direct callers of the setter functions must keep their strings alive until replacement or clear.

`BOOT_DEBUG_LOGGING` is separate. It controls early runtime log calls according to the kernel boot-debug build option and is not a persistent error channel.

## Test coverage

`test/heap/` directly exercises the shared boundary-tag allocator, including concurrency and growth through a mock region supplier. Many kernel tests also link that allocator with test-specific growth hooks.

`test/userspace_stdio_test.c` exercises concurrent close with both an active reader and a reader waiting for the per-file lock. It also checks unbuffered flush behavior for output, input, and the all-stream form.

`test/runtime_capability_state_test.c` exercises standard Stream replacement during blocked I/O, unique grant cleanup, working-directory replacement, registry PID cache invalidation, and registry replacement during a complete watch operation.

`test/platform/x86_64/syscall_test.c` verifies the kernel-side x86_64 normalized frame, six-argument dispatch, result registers, and return classification. It does not execute the userspace inline assembly stub. The HAL exception tests cover further return behavior, not the shared wrapper layer.

Service tests and in-kernel IPC tests validate lower layers, but they do not replace client-library tests. The project test organization is described in [build and test implementation](../../build-and-tests.md).
