# Upcall delivery and return

`struct user_upcall_state` in `include/core/user_upcall.h` is embedded in every `uthread`. It owns the queue, dedicated stack mapping, saved `hal_userspace_context`, active provenance, phase, reservations, and dropped count.

## Thread initialization

`uthread_prepare_internal()` in `core/threading/uthread.c` initializes upcall state before publishing the thread ID. It allocates the 32-entry queue and maps a 16 KiB read-write userspace upcall stack with one guard granule below it. The stack is lazy, like the ordinary user stack. Any queue, ID, stack, argument-copy, or context-creation failure unwinds the resources already established.

The queue lock is interrupt-saving and allowed in exception context. The stack mapping remains retained until thread destruction. Only one upcall can be active, so the same stack top is reused for later deliveries.

## Final return delivery

Every supported architecture calls `core_finalize_user_return()` in `core/user_return.c` before a final return to user mode. Kernel-mode frames are ignored. A user return first acts on thread cancellation, then calls `uthread_upcall_deliver()`.

Delivery under the upcall lock follows this state machine:

| Phase | Delivery result and transition |
| --- | --- |
| `IDLE`, empty queue | Return `USER_UPCALL_IDLE` |
| `IDLE`, queued request | Save and redirect, then enter `ACTIVE` |
| `ACTIVE` | Leave the handler running and return idle |
| `RESUME` | Change to `IDLE` and defer one return boundary |

The `RESUME` boundary prevents an immediately queued second upcall from replacing the interrupted context on the same return that restored it. Requests can continue to queue while a handler is active.

Before popping a request, delivery requires a valid stack mapping and rejects a queue head marked as a forced-reservation victim. Entries installed through the userspace Signal capability have already passed architecture alignment and executable process-mapping validation. Delivery saves the complete native integer and control frame plus FP or SIMD state through `hal_userspace_context_save()`. `hal_userspace_frame_redirect()` applies the architecture entry predicate again, then targets the copied handler entry and upcall stack with the sender and payload arguments. Only after both operations succeed does delivery pop the request and enter `ACTIVE`.

Invalid save or redirect state returns `USER_UPCALL_CONTEXT_INVALID` without consuming the request. `core_finalize_user_return()` terminates the process with `PROCESS_EXIT_SYSTEM_UPCALL_CONTEXT_INVALID`. Queue-full and impossible phase results at this boundary are fatal kernel errors.

## Returning from a handler

The handler must invoke `SYSCALL_UPCALL_RETURN`. `syscall_dispatch_user_frame()` in `kernel/src/syscall/user_frame.c` recognizes this syscall before generic dispatch and requires a user frame and current userspace thread.

`uthread_upcall_restore()` requires phase `ACTIVE`. It validates and restores the complete saved context, clears active provenance, and changes the phase to `RESUME`. For an interrupt-origin request, active state also owns a retained Signal completion target and releases it through completion after dropping the upcall lock. The syscall returns `SYSCALL_FRAME_RESTORED`, so architecture code does not overwrite registers in the restored frame with a syscall result.

A return outside an active upcall is denied. An invalid saved context leaves the active state intact, terminates the process, and reports unavailable. The dedicated `SYSCALL_UPCALL_DROPPED_COUNT` returns the current thread's saturating queue-drop counter.

## Architecture redirection

All four HAL implementations store a magic value with the native frame and save live FP or vector state. Restore requires the destination and saved frames to represent user privilege.

| Architecture | User predicate | Handler redirection |
| --- | --- | --- |
| x86_64 | Exact user CS and SS | Set RIP, use stack top minus one word, load `rdi` through `r8`, clear direction flag |
| AArch64 | SPSR mode EL0t | Require four-byte entry alignment, set ELR and `SP_EL0`, load `x0` through `x4`, clear `x30` |
| RISC-V | SSTATUS.SPP clear | Require two- or four-byte entry alignment by build, set `sepc` and `sp`, load `a0` through `a4`, clear `ra` |
| LoongArch | PRMD.PPLV level 3 | Require four-byte entry alignment, set ERA and `$sp`, load `$a0` through `$a4`, clear `$ra` |

x86 does not write a return address into the reserved stack word. The other backends explicitly clear the link register. Returning normally from a handler is therefore not a supported substitute for the upcall-return syscall.
