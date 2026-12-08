# Handlers and upcall queues

Handler registrations belong to a Signal. Pending and active upcalls belong to the target `uthread`. Structures and flags are declared in `include/core/signal.h`, `include/base/signal.h`, and `include/core/user_upcall.h`.

## Registration

`signal_register_handler()` accepts one nonnull entry and either no flags or `SIGNAL_HANDLER_FLAG_ONESHOT`. It retains the target thread and allocates a `signal_handler_binding` outside the Signal lock, then rechecks closure, target death, and duplicate registration before insertion.

Only one active handler per Signal and thread is allowed. A second registration returns `SIGNAL_HANDLER_ALREADY_REGISTERED` rather than changing the entry or flags. Clearing and registering again is required to change a persistent handler.

The userspace capability operation always targets `uthread_current()` and requires `CAP_MAP`. Before registration it applies the architecture instruction-address rules and verifies that the entry lies in an executable mapping of the current process. Null, misaligned, unmapped, kernel-space, and nonexecutable entries are rejected. There is no userspace operation for installing a handler on another thread.

`signal_unregister_handler()` removes only an active persistent or still-armed one-shot binding. It returns after detaching the binding. If scheduler wake work still owns it, reclamation is deferred until that work completes. Reclamation purges matching queued requests, releases the retained thread, and frees the binding. Removal does not cancel an upcall that is already active.

## Persistent handlers

For an ordinary publication, `signal_handler_request()` copies the entry point and supplies five handler arguments:

1. authenticated sender process ID
2. payload word 0
3. payload word 1
4. payload word 2
5. payload word 3

Persistent requests use the binding address as `origin_token`. Removal can therefore purge only queued requests from that registration while preserving unrelated FIFO entries. Signal destruction performs the same purge. The binding retains the thread while active or retired, not once per queued request.

## One-shot handlers

A one-shot remains registered until an enqueue succeeds. Queue-full failure leaves it armed for a later publication. After admission, send removes it from the active list and places the binding on the retired list so scheduler wake work can finish safely.

The admitted request is non-evictable and uses origin token zero. It is autonomous after admission. Clearing the handler reports not registered, thread receiver cleanup does not purge it, and Signal destruction leaves it queued. Thread upcall-state destruction eventually discards it.

A later registration by the same thread can reuse the retired binding after its scheduler wake finishes. Reuse can change the entry and can switch between one-shot and persistent behavior. It does not modify earlier autonomous one-shot requests already in the queue.

## Fixed-capacity queue

Every userspace thread allocates 32 `user_upcall_request` slots in `uthread_upcall_state_init()`. `head` and `count` implement a FIFO ring under the thread's upcall lock. Normal enqueue fails with `USER_UPCALL_QUEUE_FULL` when occupied entries plus reserved free slots reach capacity. The dropped counter increments and saturates at `UINT64_MAX`.

Enqueue sets the target thread's interrupt-request flag. Signal publication separately drains its binding wake list through `sched_interrupt_thread()` after releasing the Signal lock. That step wakes an interruptible Signal wait and asks a remote CPU to reschedule when needed. Queueing does not execute the handler directly.

Wake work retains the Signal while it uses a binding. Handler removal, thread receiver cleanup, and Signal destruction can therefore detach a binding without spinning. The last in-progress wake performs deferred binding reclamation and releases the Signal reference.

## Coalesced publication

`signal_send_coalesced()` marks a persistent request coalescible and calls `uthread_upcall_enqueue_latest()`. That function removes older pending requests only when origin, nonzero binding token, and coalescible flags all match. It never removes a normal, non-evictable, reserved, active, or unrelated request. Remaining requests keep FIFO order and the replacement is appended as newest.

Intentional replacement does not increment the dropped counter. One-shot sends use normal enqueue even when the publication carries the coalescing flag, so admitted one-shot requests remain independent.

## Forced admission

`signal_send_force()` is used by the interrupt path. Before changing Signal state, it calls `uthread_upcall_force_reserve()` for every live handler while holding the Signal lock.

- A queue with free capacity reserves one slot.
- A full queue marks its oldest evictable request as the reserved victim.
- A full queue containing only non-evictable or already reserved requests rejects the reservation.

Any rejection cancels earlier reservations and aborts before changing generation, latest value, handlers, or blocked waiters. A successful commit consumes the free reservation or removes the marked victim, appends a non-evictable request, and records victim eviction as a drop. Regular enqueue cannot consume reserved capacity.

Delivery or purge can create free capacity while a victim is reserved. `uthread_upcall_rebalance_force_reservations_locked()` converts the victim reservation into a free-slot reservation so commit still succeeds. Failure of a commit after a successful Signal preflight is treated as an internal invariant violation with `hcf()`.

See [interrupt-originated Signals](interrupt-signals.md) for the completion metadata added to forced hardware requests.
