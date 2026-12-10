# Syscalls, constraints, and tests

## Userspace surface

`kernel/src/syscall/time.c` implements four direct operations. `userspace/system/time.c` wraps them through declarations in `userspace/include/system/time.h`.

| Wrapper | Kernel operation | Implemented result |
|---|---|---|
| `sched_yield()` | `SYSCALL_YIELD` | requeue and dispatch the current eligible thread |
| `sleep_ms(ms)` | `SYSCALL_SLEEP_MS` | yield for zero, otherwise block until a tick deadline |
| `tick_count(out)` | `SYSCALL_TICK_COUNT` | return the global scheduler tick count |
| `monotonic_time_ns(out)` | `SYSCALL_MONOTONIC_TIME_NS` | return elapsed nanoseconds from the kernel-defined epoch |

The output wrappers reject null pointers locally with `SYSCALL_STATUS_BAD_ARGUMENT`. They write the output only after a successful syscall.

`sleep_ms()` returns `UNAVAILABLE` when no periodic frequency is active or the source is lost while the caller waits, `BAD_ARGUMENT` when the requested deadline cannot be represented, and `FAILED` when the scheduler refuses the block for another reason. The monotonic syscall returns `UNAVAILABLE` when the source was not initialized or its selected hardware counter cannot be read.

The tick syscall does not return the configured frequency. Raw tick values are useful for diagnostics, but the userspace API does not provide a complete conversion contract. `monotonic_time_ns()` is the only userspace interface expressed in a fixed unit.

Limine's boot-time UTC snapshot is exposed to the userspace through the private `BOOT_TIME` kernel resource.

All supported targets use 64-bit `uintptr_t`, so the direct syscall result carries the full 64-bit tick or nanosecond value on the current platforms.

## Guarantees implemented today

- Successful monotonic reads never return below the largest value already published by another successful read.
- The monotonic epoch is arbitrary and captured during boot initialization.
- Nonzero millisecond waits round upward to at least one scheduler tick.
- A sleep deadline is ordered with other timed waits under `sched_sleep_lock`.
- Timer expiry, ordinary wake, cancellation, and interruption cannot each make the same waiter runnable because they compete for one wait-status transition.
- Periodic backends report their programmed integer frequency rather than assuming the requested rate was exact.
- Late absolute timer delivery advances scheduler time, CPU accounting, and timeslices by every elapsed interval.
- Periodic source loss releases armed deadline waiters and prevents new deadline insertion.

## Current constraints

This subsystem is provisional. In particular, the implementation currently has:

- one global periodic callback and no general kernel timer objects
- one global scheduler deadline list with linear ordered insertion
- a fixed 100 Hz production request in `kernel/src/init.c`
- tick-rounded sleeps rather than high-resolution hardware deadlines
- no real-time clock, civil time, clock adjustment, or suspend accounting
- no userspace clock-resolution or periodic-frequency query
- no runtime source reselection after monotonic initialization
- no per-CPU independently programmed scheduler timers
- no tickless idle or deadline-driven timer programming

Hardware-counter wrap and regression are converted to a nondecreasing result through the high-water mark. Scheduler tick wrap has no explicit serial-number handling. Deadline arithmetic rejects an addition that would wrap.

The periodic callback carries an elapsed interval count. AArch64 and RISC-V derive it while moving a late absolute hardware deadline into the future. x86_64 and LoongArch periodic hardware report one interval for each interrupt.

## Failure scope

Periodic-clock failure is recoverable after boot. Cooperative yield and untimed waits can still operate. New sleeps and timed synchronization fail, while armed deadline waiters are removed from both scheduler and synchronization queues and made runnable with an unavailable status. Preemption stops, and a scheduler-backed monotonic source remains at its last value.

A hardware monotonic source is independent of that periodic failure. Conversely, a working periodic source can provide the scheduler fallback when the architecture counter is unavailable.

Userspace learns about periodic source loss when an affected `sleep_ms()` call returns `UNAVAILABLE`. Timed kernel synchronization interfaces return their existing false result because those APIs do not expose a distinct failure code.

## Test coverage

`test/base/time_test.c`, registered as `base_time`, covers upward rounding, zero conversion, saturation, wide frequencies, deadline addition, invalid input, and overflow.

`test/core/time_test.c`, registered as `core_time`, covers:

- arbitrary hardware origins and a non-round frequency
- resolution calculation
- regression clamping
- concurrent high-water-mark publication
- scheduler-tick fallback
- periodic configuration sealing for the scheduler fallback
- unavailable sources and invalid output
- nanosecond saturation

`test/syscall/time.c`, part of the `syscall` test executable, covers unavailable sleep, overflow rejection, tick reads, monotonic reads, zero-duration yield, and blocking until a tick deadline.

Scheduler tests such as `test/sched/preemption.c`, `test/sched/statistics.c`, `test/sched/sleep_interrupt.c`, and `test/sched/cancellation.c` cover local and remote tick handling, multi-interval accounting, clock-loss wakeup, and wait races. Kernel selftests in `kernel/test/selftests/sched_mutex.c`, `kthread.c`, `semaphore.c`, `condvar.c`, and `rwlock.c` exercise the real platform timer through sleep and timeout behavior.

There are no focused native tests for the four hardware clock backends. Their register programming and firmware discovery are exercised only through architecture boot and in-kernel integration paths.
