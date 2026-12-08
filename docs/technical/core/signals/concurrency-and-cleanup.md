# Concurrency, cleanup, and tests

Signals combine the ID table, per-Signal state, per-thread upcall queues, scheduler wait queues, and optional Interrupt state. The implementation avoids holding a Signal lock across scheduler or hardware operations that can acquire unrelated locks.

## Locking and race invariants

- `signal_table.lock` protects ID lookup, insertion, removal, and thread-cleanup traversal.
- `signal.lock` protects closure, message state, registrations, cursors, wake bookkeeping, interrupt binding, outstanding completion state, and the cached capability-object ID.
- `signal.waiters.lock` protects the scheduler wait queue. Blocking takes it before `signal.lock` for the final predicate check.
- `uthread.upcall.lock` protects queue slots, reservations, phases, saved context, and drop accounting.
- Interrupt routing and object locks are released before Signal publication.

Send holds `signal.lock` while taking target upcall locks. Purge and upcall-state destruction call `signal_interrupt_upcall_complete()` only after releasing the upcall lock. This prevents the reverse upcall-to-Signal lock order.

Scheduler interruption happens after releasing `signal.lock`. Each binding has `wake_queued` and `wake_in_progress` state, and active wake work retains the Signal. Removal detaches a binding immediately and defers its purge and release when a wake still owns it. The final wake performs reclamation after dropping the Signal lock.

Signal readiness releases the Signal lock before looking up and locking an Interrupt. Signal destruction also marks closure before calling into the Interrupt. These handoffs avoid a Signal and Interrupt lock cycle. Interrupt dispatch references and `dispatch_count` protect both objects while publication runs.

Signal destruction treats Interrupt detachment as a two-phase operation. The prepared state retains both cross-references until Signal registry removal either commits the detach or restores the binding. Concurrent Interrupt-side unbind is recognized as an already completed detach.

## Thread and process cleanup

Userspace-thread exit closes its Signal receivers before publishing the terminal scheduler state. New registrations, wait bindings, and upcall enqueues then reject the target. After the context switch reaches `ZOMBIE`, the reap callback scans every registered Signal under the table lock and removes active handlers, retired bindings, and synchronous subscriptions for that thread. This cleanup runs for joinable threads even though their descriptors remain available for a later join. Descriptor destruction also closes receivers before removing the thread ID.

It releases retained thread references and purges persistent queued requests after dropping table and Signal locks. Autonomous one-shot requests are not purged because their token is zero. Later `uthread_upcall_state_deinit()` discards every remaining queued request and the active request, reports interrupt-origin completions without rearming, clears the thread interrupt flag, and frees the queue.

The upcall stack is unmapped with the thread's other mappings before final descriptor release. A detached terminated thread reaches this path from `uthread_reap_callback()`. A joinable terminated thread retains its descriptor until `uthread_deinit()` runs during join or process destruction, but it no longer retains Signal registrations or accepts delivery after zombie publication. An Interrupt capability's process cleanup separately unbinds an Interrupt when the disappearing process was the recorded binder.

Signal destruction wakes synchronous waiters after marking the object closed. Wait calls hold transient Signal and capability-object references while blocked, so object storage remains valid until they return. Detached wait bindings may be freed because a woken waiter rechecks closure before looking up its binding.

Final-grant cleanup first closes an unbound Signal under `signal.lock`, then conditionally removes its capability object only if no grant or active call appeared. Closing rejects concurrent publication candidates. If the conditional check fails, cleanup reopens the Signal without changing its receivers or remembered value.

## Failure and rollback

- Signal creation rolls back allocation when ID publication fails.
- Wait and handler allocation occurs before insertion and releases the retained thread on recheck failure.
- Normal send keeps the publication when individual handler delivery fails.
- Forced send cancels all reservations and publishes nothing when preflight fails.
- Userspace result-copy failure does not roll back a send or wait consumption.
- Invalid delivery or restored context terminates the process rather than returning through an unchecked frame.
- Interrupt mask and unmask failures preserve pending or bound state where the core can safely retry. Late Signal-destruction rollback restores the complete binding before reopening the Signal.

## Implementation limits

- Upcall capacity is fixed at 32 requests per thread. There is no dynamic growth or priority ordering.
- Handler and wait registration counts are heap-limited and do not have explicit per-process quotas.
- A wait has no timeout variant.

## Test coverage

`test/ipc/signal.c` covers object lifetime, final-grant cleanup with delegation, concurrent capability-object publication and replacement, failed-grant retry, independent wait cursors, generation wrap rebasing, blocking races, handler and wait coexistence, partial delivery, coalescing, forced preflight and eviction, one-shot retirement, terminal joinable-thread rejection and cleanup, rights, and diagnostic counters.

`test/core/user_upcall_test.c` covers request validation, FIFO delivery, active and resume phases, context restoration, purge, coalescing, saturation, forced reservations, eviction, cancellation, and reservation rebalancing. `test/core/upcall_syscall_test.c` covers special return dispatch, return outside a handler, invalid-context process termination, and dropped-count reporting. `test/core/user_return_test.c` covers cancellation and delivery at final user return.

`test/ipc/interrupt.c` covers pending and retrigger behavior, completion barriers, one-shot rearm behavior, and binding lifecycle. `test/kernel_capability/interrupt.c` covers binding authority and process cleanup. x86 frame behavior is covered by `test/platform/x86_64/userspace_test.c` and `test/platform/x86_64/syscall_test.c`. Equivalent isolated userspace-frame tests are not present for RISC-V or LoongArch.
