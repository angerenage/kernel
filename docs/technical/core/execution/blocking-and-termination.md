# Blocking and termination

## Wait queues and race arbitration

`struct thread_wait_queue` is a FIFO intrusive queue protected by its own interrupt-saving spinlock. Blocking APIs require the caller to hold this lock. This lets a subsystem check its predicate, take the queue lock, release its own state lock, and block without opening a lost-wakeup window.

Before dispatching away, `sched_block_current_locked()` sets:

- state to `BLOCKED`
- a subsystem-specific `block_reason`
- `blocked_queue` to the queue
- `wait_status` to `PENDING`

Wake, timeout, cancellation, and interrupt paths race through an atomic compare-and-exchange from `PENDING` to their terminal wait status. Only the winner removes the thread from all applicable queues and calls `sched_make_runnable()`. Later contenders observe the changed status and do not enqueue it again.

The blocking handoff checks actionable cancellation before and after queue insertion. If cancellation wins during the handoff, the scheduler removes the thread or requeues it rather than leaving a canceled current thread stranded as blocked. `test/sched/cancellation.c` exercises these boundaries.

`sched_wake_one()` skips stale entries until it wins one status transition. `sched_wake_all()` repeats that operation. The awakened thread is not given the protected resource. It becomes runnable and must recheck the subsystem predicate.

## Timed waits and sleep

The scheduler owns one global deadline-ordered sleep list protected by `sched_sleep_lock`. `sched_block_current_until_locked()` links a thread into both the subsystem queue and sleep list before dispatch. Timer expiry wins the same wait-status transition, removes the subsystem link, and makes the thread runnable.

`sched_sleep_until_tick()` uses only the sleep list. `kthread_sleep_ms()` converts milliseconds using the HAL clock frequency and treats the sleep boundary as a cancellation point. Deadline conversion failure, including an unusable clock frequency or overflow, is reported as failure.

Sleep and timed-wait deadlines use scheduler ticks, not wall-clock time. Remote timer ticks are accounted when the target CPU processes its interrupt exit. Periodic source loss removes every armed deadline waiter from both the sleep list and any subsystem wait queue, then makes it runnable with an unavailable status.

## Interruptible waits

`sched_interrupt_thread()` always records `THREAD_FLAG_INTERRUPT_PENDING`. It wakes a blocked thread only while `THREAD_FLAG_WAIT_INTERRUPTIBLE` is set. The interruptible blocking API enables that flag across the handoff and returns whether the wake status was `INTERRUPTED`.

An interrupt for a running remote thread requests rescheduling and sends a CPU kick. Ordinary mutex, semaphore, condition-variable, and join waits are not made interruptible by default.

## Parking

`kthread_park()` implements a binary permit in `THREAD_FLAG_PARK_PERMIT`.

- If a permit already exists, park consumes it and returns without blocking.
- Otherwise the thread waits on its private `park_waiters` queue.
- `kthread_unpark()` stores one permit and wakes one parked waiter.
- Repeated unparks coalesce because there is only one flag.

Park checks cancellation before and after blocking. It is not a counting semaphore. `test/kthread/park.c` covers permit-before-park and wake behavior.

## Cancellation

`thread_request_cancel()` atomically sets `THREAD_FLAG_CANCEL_PENDING` and calls `sched_cancel_thread()`. Cancellation is actionable only when pending and not disabled.

For a blocked thread, scheduler cancellation competes for `wait_status`, removes wait and sleep links, and makes the thread runnable. For a running thread, it requests rescheduling. It does not directly set `EXITING` from another CPU.

`kthread_testcancel()` performs the terminal action at cancellation points by calling `sched_exit_current(THREAD_EXIT_CODE_CANCELLED)`. Blocking synchronization operations, yield, sleep, park, and the return-to-userspace path test cancellation. `thread_set_cancel_enabled()` can defer it, and re-enabling an already pending request asks the scheduler to act.

Cancellation cannot unwind C frames or release held locks. Code must not allow a cancellation point while owning a sleeping lock unless it has arranged cleanup itself.

## Exit and deferred reaping

`sched_exit_current()` performs a two-stage transition:

1. Userspace threads stop accepting new Signal waits, handler registrations, and upcalls.
2. The current thread abandons its owned mutexes and rwlock holds, restoring base priority and waking eligible waiters.
3. `thread_mark_exiting()` locks the thread's join queue, stores the result, and publishes `THREAD_STATE_EXITING`.
4. Dispatch selects another thread. The old descriptor is placed in the CPU's single deferred-reap slot while its kernel stack is still active.
5. On the new stack, `sched_finish_context_switch()` locks the old join queue, changes the state to `ZOMBIE`, captures the reap callback, and unlocks.
6. Joiners are woken for a joinable thread.
7. The callback removes Signal receivers and then performs owner cleanup. It may destroy a detached descriptor, so the scheduler never accesses the old record afterward.

The explicit distinction prevents stack unmapping and descriptor free while architecture switch code still uses the outgoing stack. `thread_is_reap_safe()` therefore accepts only `ZOMBIE`.

## Joining and detachment

Kernel and process thread joins reject self-join, idle threads, and detached targets. Before waiting, a caller claims exclusive join ownership under the target's join-queue lock. A second join and concurrent detach are rejected while that claim exists. A timed-out or failed join releases its claim so another caller can retry. A successful join consumes the claim permanently.

After the target reaches `ZOMBIE`, kernel-thread join publishes the exit code and leaves reclamation to `kthread_destroy()`. Destruction of a zombie kernel thread requires the successful join claim. `process_join_thread()` captures the result and calls `uthread_deinit()`, which removes the descriptor from its process.

Detachment must occur before terminal state. Detached owner callbacks reclaim the descriptor automatically after zombie publication. The userspace-thread callback updates aggregate process state for both joinable and detached threads, but automatically reclaims only detached thread descriptors.

Relevant tests include `test/kthread/cancellation.c`, `test/kthread/join.c`, `test/kthread/lifecycle.c`, `test/sched/wait_queue.c`, `test/sched/sleep_interrupt.c`, `test/sched/cancellation.c`, and `test/process/threads.c`.
