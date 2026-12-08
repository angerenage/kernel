# Concurrency, cleanup, and limits

## Locking and publication

Each CPU run queue has its own spinlock, while the current-thread pointer and rescheduling state belong to `struct cpu` and are accessed atomically. Local dispatch does not hold one scheduler lock across the context switch. Wait-queue membership is serialized by the queue lock. The global sleep lock nests after a wait-queue lock for timed waits. Atomic `wait_status` transitions select exactly one wake reason before either link is removed.

Process lifecycle operations that must coordinate a join use this order:

1. `process.join_wait_queue.lock`
2. `process.lock`

Thread exit uses the thread join-queue lock to publish `EXITING` and later `ZOMBIE`. Owner callbacks take process locks only after the scheduler has released the thread join lock. Detached reclamation runs after the callback has all state it needs, and scheduler code does not touch the descriptor again.

The debug lock classes in `include/core/lock.h` enforce increasing spinlock order and IRQ-save requirements when `CORE_LOCK_DEBUG` is enabled. They diagnose violations by entering `hcf()`. They do not provide deadlock recovery in ordinary builds.

## Reference and reclamation invariants

- A process PID table entry owns one reference until `process_destroy()` unregisters it.
- `process_acquire()` retains under the ID-table lock. Final address-space and channel cleanup waits for the last release.
- A userspace thread begins with one owner reference. ID lookup retains it only while `dying` is false.
- A committed userspace thread stays in its process list through `ZOMBIE`. Only deinitialization removes that ownership.
- A scheduler reap callback may free a detached descriptor. It must be the last scheduler interaction with that thread.
- Kernel and userspace stacks cannot be unmapped before zombie publication because `EXITING` still executes on the kernel stack.

Capability handlers acquire process and thread references before using identifiers. Grant removal is a separate lifetime described in [capability objects and lifetimes](../capability/objects-and-lifetimes.md).

## Rollback boundaries

Process and userspace thread creation use prepare, publish, and commit phases. Before scheduler commit, failure can remove grants, mappings, IDs, and descriptors without racing execution. After `sched_make_runnable()` succeeds, the new thread may run immediately on another CPU. Later response-copy failure cannot be treated as if commit never happened.

`uthread_prepare()` releases argument storage, each established stack mapping, the thread ID, upcall state, and name in reverse order. `process_commit_*()` removes a failed scheduler admission from the process list and releases the main-thread claim.

Dispatch can fail when address-space activation fails. The selected thread is requeued and the still-active previous descriptor is restored. The scheduler does not run a thread in an address space whose activation failed.

Timed wait setup fails without blocking when deadline conversion overflows or the HAL clock cannot provide a usable frequency. Semaphore count overflow is reported. Synchronization misuse that violates required ownership is either rejected or treated as fatal depending on the API.

## Implemented limits

- The scheduler supports at most 64 CPUs.
- Run queues are per CPU with no work stealing, affinity masks, or migration pass.
- Default timeslices are four ticks. There is no userspace scheduling policy interface.
- Cancellation is deferred and cooperative. Terminal transition releases owned mutex and rwlock state, but it does not unwind frames or release arbitrary owner-managed resources.
- Application-processor idle threads poll instead of using the HAL park path.
- Kernel stacks are fixed at 16 KiB. Userspace stacks default to 64 KiB and do not grow by changing mapping bounds.
- RISC-V context initialization currently rejects vector register lengths other than 16 bytes.
- A thread can hold read ownership in at most 16 distinct rwlocks at once.
- Sleeping synchronization has no destruction protocol and no userspace futex interface.

## Tests and coverage boundaries

Native suites under `test/thread/`, `test/kthread/`, `test/uthread/`, `test/process/`, and `test/sched/` exercise state transitions, rollback, placement, preemption, exclusive join claims, wait races, cancellation, and deferred reaping. Synchronization tests are `test/core/mutex_test.c`, `test/core/rwlock_test.c`, `test/core/semaphore_test.c`, and `test/core/condvar_test.c`.

Kernel selftests under `kernel/test/selftests/` exercise the same mechanisms with real context switches and timer interrupts. Architecture tests cover initial userspace contexts and return-frame validation.
