# Kernel time implementation

> This chapter is an implementation snapshot. The time subsystem is one of the oldest and least-developed kernel components. Its interfaces, source selection, and scheduler integration are provisional and are likely to change.

The current implementation has two related but distinct time domains.

| Domain | Source | Main consumers |
|---|---|---|
| monotonic nanoseconds | an architecture counter, with scheduler ticks as a fallback | `time_monotonic_now()`, the monotonic-time syscall, and tracing |
| scheduler ticks | one periodic HAL callback and the global `sched_ticks` counter | preemption, sleeps, timed waits, AP startup, and diagnostics |

Neither domain represents civil time. There is no real-time clock API, calendar conversion, time zone state, timer object, alarm facility, or userspace clock-resolution query.

## Implementation map

- [Monotonic clock](monotonic-clock.md) explains source selection, epochs, counter conversion, monotonic clamping, and concurrent reads.
- [Scheduler ticks, timeouts, and sleep](ticks-timeouts-and-sleep.md) follows periodic delivery through the scheduler, deadline conversion, blocking, wakeup, and cancellation.
- [HAL clock backends](hal-clock-backends.md) describes the singleton clock contract and the x86_64, AArch64, RISC-V, and LoongArch implementations.
- [Syscalls, constraints, and tests](interfaces-constraints-and-tests.md) documents the userspace surface, failure behavior, implementation limits, and coverage.

The scheduler data structures and wait-state arbitration are documented in [scheduling and preemption](../execution/scheduling.md) and [blocking and termination](../execution/blocking-and-termination.md). Architecture interrupt entry and CPU kicks are covered by [timers, CPU kicks, and scheduling](../../hal/timers-and-kicks.md).

## Boot sequence

`kernel_main()` in `kernel/src/init.c` establishes time support in two stages.

1. `hal_clock_init()` runs after scheduler initialization and before application-processor startup.
2. A temporary 100 Hz periodic source bounds SMP startup when more than one CPU is present.
3. That source stops after the AP startup sequence.
4. Capability initialization and optional selftests run.
5. `boot_start_timer_counter()` requests the normal 100 Hz periodic source.
6. `time_monotonic_init()` selects a monotonic source and captures its arbitrary origin.

The temporary SMP clock is required on a multi-CPU boot. Failure to start it is fatal. Failure to start the normal runtime clock or initialize monotonic time is logged, but boot continues. An unavailable runtime clock rejects new deadline waits and releases any armed deadline waiters. See [kernel initialization](../../kernel/initialization.md) for the surrounding order.

## Ownership boundary

Time state is held in static kernel and HAL storage. There are no reference-counted clock objects and no per-process ownership. The HAL owns timer programming and its callback record. Core time owns the selected monotonic source and high-water mark. The scheduler owns tick count, deadline ordering, and blocked threads.

The boot path is the only production owner of `hal_clock_start()` and `hal_clock_stop()`. Tests also start temporary clocks. Callers pass a borrowed callback and context that must remain valid until the clock is stopped or replaced. A callback receives the number of periodic intervals represented by the delivery. Zero reports that an active source was lost. When monotonic time selects scheduler ticks, it seals the periodic configuration for the rest of the boot.
