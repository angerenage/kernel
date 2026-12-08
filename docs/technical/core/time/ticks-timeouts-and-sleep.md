# Scheduler ticks, timeouts, and sleep

## Global tick domain

`core/threading/sched.c` owns `sched_ticks`, one global 64-bit counter protected by `sched_sleep_lock`. `sched_tick_count()` reads it under that lock. The counter starts at zero in `sched_init()`. `sched_tick()` advances it by one, while `sched_tick_advance()` applies a backend-reported interval count in one operation.

At normal boot, `boot_clock_tick()` in `kernel/src/init.c` is the periodic HAL callback. The hardware source is started on the bootstrap processor.

1. The callback passes its elapsed interval count to `sched_tick_advance()` locally.
2. `sched_tick_advance()` accounts that many local CPU ticks and increments `sched_ticks` by the same count.
3. It removes every deadline entry due at the new tick and makes each winning waiter runnable.
4. It charges the local current thread's timeslice.
5. `boot_clock_tick()` calls `sched_tick_remote_advance()` for every other online CPU with the same count.
6. Idle samples are accounted directly in the remote CPU's statistics. A kick is needed only for a pending reschedule or older pending ticks. Non-idle samples accumulate in the atomic pending-tick count and request a scheduler kick.
7. The target consumes pending ticks and handles preemption in `sched_handle_interrupt_exit()`.

Only the local scheduler advance changes the global deadline domain. Remote accounting does not increment `sched_ticks` again. One hardware callback can represent multiple global timeout ticks while distributing the same accounting count to all online CPUs.

## Milliseconds to deadlines

`base/time.c` provides the shared arithmetic used by sleeps and timed synchronization.

`time_ms_to_ticks()` computes `ceil(ms * hz / 1000)`. A nonzero duration therefore consumes at least one tick. Multiplication overflow saturates the relative count at `UINT64_MAX`. A null output or zero frequency fails.

`time_tick_deadline_from_ms()` rejects a zero timeout, converts the duration, and adds it to the current tick. Addition overflow fails without changing the caller's output.

At 100 Hz, 1 ms becomes one 10 ms tick and 11 ms becomes two ticks. The conversion guarantees a deadline no earlier than the requested duration according to the configured tick rate. Scheduler and interrupt latency can make the actual wake later.

## Sleep execution path

`syscall_sleep_ms()` in `kernel/src/syscall/time.c` treats zero specially by calling `sched_yield()`. For a nonzero duration it reads `hal_clock_frequency()`, creates an absolute deadline from the current scheduler tick, and calls `sched_sleep_until_tick()`.

`sched_sleep_until_tick()` then:

1. rejects a missing CPU, missing current thread, idle thread, or terminated thread
2. returns immediately when the deadline has already passed
3. marks the current thread blocked for `THREAD_BLOCK_SLEEP`
4. sets its wait status to `PENDING`
5. inserts it into the deadline-ordered sleep list
6. removes and restores it if cancellation is already actionable
7. dispatches another thread

On timer expiry, `sched_tick()` removes the head entries whose `wake_deadline_tick` is due. A pure sleeper has no subsystem wait queue, so the winning status becomes `SIGNALED`. A timed mutex, semaphore, condition-variable, reader-writer lock, or join waiter also has a subsystem queue, so expiry changes its status to `TIMED_OUT` and removes that second link before making it runnable.

Wake, timeout, interruption, and cancellation arbitrate through an atomic transition from `PENDING`. This prevents two paths from enqueueing the same thread. The complete wait-state invariant is documented in [blocking and termination](../execution/blocking-and-termination.md).

## Kernel callers

`kthread_sleep_ms()` in `core/threading/kthread.c` uses the same conversion and sleep list. It tests cancellation before conversion and after wake. A zero duration yields. An unavailable clock, overflow, or failed scheduler block returns false.

Timed synchronization in `core/sync/mutex.c`, `rwlock.c`, `semaphore.c`, and `condvar.c` also derives deadlines from `hal_clock_frequency()` and `sched_tick_count()`. `kthread_timed_join()` uses the same domain.

These operations depend on continuing periodic delivery. They do not use the continuous monotonic counter and do not install independent hardware deadlines.

## Failure and cleanup

No allocation occurs during deadline conversion. Sleep-list insertion is intrusive through fields in `struct thread`, so there is no allocation rollback.

Cancellation removes the thread from the sleep list while holding `sched_sleep_lock`. Timed wait cancellation also removes the subsystem queue link through the common scheduler cancellation path. Thread teardown is not allowed to reclaim the descriptor until it is no longer linked and has crossed the scheduler's deferred-reaping boundary.

If the runtime clock cannot start, `hal_clock_frequency()` remains zero and new millisecond sleeps and timed waits fail during deadline creation. Runtime loss also publishes frequency zero. `sched_timer_unavailable()` marks the deadline domain unavailable, removes every armed sleeper from the deadline list and any synchronization queue, and makes each thread runnable with `THREAD_WAIT_STATUS_UNAVAILABLE`. New scheduler deadline insertions fail even if they raced with the frequency change.
