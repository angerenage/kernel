# Signals and userspace upcalls

Signals are kernel objects that remember one authenticated four-word message and broadcast each publication to asynchronous handlers and synchronous waiters. Upcalls are per-userspace-thread requests delivered only at a validated return to user mode.

The two mechanisms have different lifetimes. A Signal owns registrations and synchronous cursors. A userspace thread owns its fixed-capacity upcall queue, active saved context, and dedicated upcall stack. Queued requests copy their entry point, arguments, and kernel provenance rather than retaining the Signal.

## Implementation map

- [Signal objects and capabilities](objects-and-capabilities.md) covers creation, identifiers, references, capability rights, syscalls, destruction, and ownership.
- [Publication and synchronous waiting](publication-and-waiting.md) follows ordinary sends, remembered values, generation cursors, blocking, cancellation, and wakeup races.
- [Handlers and upcall queues](handlers-and-queues.md) covers persistent and one-shot registrations, coalescing, forced admission, queue limits, and handler removal.
- [Upcall delivery and return](delivery-and-return.md) describes thread initialization, queue phases, complete context save, handler entry, the return syscall, and architecture differences.
- [Interrupt-originated Signals](interrupt-signals.md) follows binding, hardware event coalescing, completion barriers, and rearming.
- [Concurrency, cleanup, and tests](concurrency-and-cleanup.md) collects lock ordering, reference invariants, thread and process teardown, failure paths, limits, and coverage.

## Layer boundaries

`core/signal.c` owns Signal state and receiver registrations. `core/user_upcall.c` owns each thread's request queue and active context. `kernel/src/capability/signal.c` authorizes operations, while `kernel/src/syscall/signal.c` transfers direct syscall arguments and results. `core/user_return.c` and the HAL userspace hooks perform final delivery.

Signal capabilities use the common grant and delegation machinery described in [capability and IPC](../capability/index.md). Blocking and cancellation use the scheduler rules in [blocking and termination](../execution/blocking-and-termination.md). Hardware source ownership and controller acknowledgement remain in the [HAL interrupt chapter](../../hal/interrupts/index.md).
