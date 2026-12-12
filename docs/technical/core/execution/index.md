# Process, thread, and synchronization implementation

The execution subsystem combines process ownership, thread contexts, per-CPU scheduling, wait queues, and sleeping synchronization. These mechanisms share `struct thread`, but process storage, thread storage, and scheduler execution state have separate lifetimes.

## Implementation map

- [Processes and ownership](processes.md) describes process creation, thread attachment, process state, joining, detachment, termination, and final storage release.
- [Process domains](process-domains.md) describes immutable membership, hierarchical termination and independent domain lifetime.
- [Threads and execution contexts](threads-and-contexts.md) describes generic thread state, kernel and userspace stacks, architecture contexts, startup, and transitions between kernel and user mode.
- [Scheduling and preemption](scheduling.md) describes per-CPU run queues, placement, dispatch, address-space switching, timer preemption, idle threads, and affinity.
- [Blocking and termination](blocking-and-termination.md) follows wait admission, wake races, sleep, parking, cancellation, joining, and deferred reclamation.
- [Sleeping synchronization](synchronization.md) describes mutexes, reader-writer locks, semaphores, and condition variables as scheduler clients.
- [Concurrency, cleanup, and limits](concurrency-and-limits.md) collects lock ordering, reference rules, rollback boundaries, unsupported use, and test coverage.

## Principal records

`struct process` in `include/core/process.h` owns a userspace address space, a list of userspace thread descriptors, process join state, IPC channel state, and cached capability object identifiers.

`struct thread` in `include/core/thread.h` is the scheduler-visible record. It contains the architecture context, kernel stack bounds, state, run and wait links, cancellation flags, priority, timeslice, owner pointer, and optional reap callback. `struct kthread` and `struct uthread` embed it as their first member.

`struct sched_cpu_state` in `core/threading/sched.c` is private to the scheduler. Each instance holds a priority-ordered run queue, an idle descriptor, pending remote-tick accounting, and scheduling statistics. The corresponding `struct cpu` holds the current-thread pointer, rescheduling state, context-switch marker, and deferred-reap slot. A separate global sleep queue orders timed waits by deadline.

The synchronization types in `include/core/mutex.h`, `include/core/rwlock.h`, `include/core/semaphore.h`, and `include/core/condvar.h` add ownership or count state around `struct thread_wait_queue`.

## State boundaries

A process thread may be attached while its scheduler state is `NEW`, `READY`, `RUNNING`, `BLOCKED`, `EXITING`, or `ZOMBIE`. `process.thread_count` counts attached descriptors, not live threads. It decreases only when `uthread_deinit()` removes a descriptor.

Thread termination has two publications. `thread_mark_exiting()` records the result while the thread still runs on its kernel stack. After another context is active, scheduler finalization changes the state to `ZOMBIE`, wakes joiners, and invokes the owner reap callback. Only `ZOMBIE` is safe for descriptor or stack reclamation.

The process state is a separate aggregate. Normal completion can move a process directly from `RUNNING` to `ZOMBIE` after every attached thread is a zombie. Explicit termination first records `EXITING` and requests cancellation of the remaining threads.

The related authority and storage rules are documented in [capability and IPC](../capability/index.md) and [memory](../memory/index.md). Userspace signal delivery is documented in [signals and userspace upcalls](../signals/index.md).
