# Timers, CPU kicks, and scheduling

This page describes the HAL boundary used to interrupt a running or parked CPU. Clock selection and register programming are documented in [kernel time](../core/time/index.md). Interrupt-controller delivery is documented in [hardware interrupts](interrupts/index.md).

## Periodic delivery boundary

`include/hal/clock.h` exposes a single process-wide periodic source. The kernel supplies a callback to `hal_clock_start()`, then receives that callback from the platform interrupt path at the actual rate reported by `hal_clock_frequency()`. Each delivery carries the number of elapsed intervals, or zero when an active backend loses the source.

The boot sequence uses this interface twice. `kernel_cpu_boot_start_aps()` requests a temporary 100 Hz source while the bootstrap CPU waits for application processors. Failure is fatal only when an SMP startup wait needs that bounded wake source. `boot_start_timer_counter()` later requests the normal 100 Hz scheduler clock. That failure is nonfatal, but timed waits and timeslice preemption then lack normal tick progress.

Backend configuration and callback lifetime are covered by [HAL clock backends](../core/time/hal-clock-backends.md). The callback owner stops the temporary source before installing the runtime source, so the two uses do not overlap.

## Scheduler tick flow

The runtime callback is `boot_clock_tick()` in `kernel/src/init.c`. Periodic delivery currently starts on the bootstrap processor.

1. `sched_tick_advance()` advances the global tick count and expires due sleep and timed-wait records.
2. The callback charges the current CPU's running thread for every elapsed interval.
3. For each other `ONLINE` CPU, `sched_tick_remote_advance()` samples the published activity. Idle samples are accounted directly without queuing a timeslice charge. Non-idle samples increment the pending-tick count and request a kick.
4. Idle targets are kicked only if a reschedule request or older pending ticks remain, runnable work continues to send its own kick. A kicked target enters its platform interrupt path.
5. `sched_handle_interrupt_exit()` consumes pending ticks on the target CPU and performs requested preemption when useful work is runnable.

The timer handler does not manipulate a remote CPU's run queue or current-thread state. Atomic idle counters record idle samples directly, atomic pending state carries non-idle ticks to the owning CPU. A source-loss report instead moves armed deadline waiters back to runnable state and leaves untimed scheduler work available.

## CPU kick contract

`hal_cpu_kick()` requests prompt execution on a target CPU after the scheduler has published runnable work or pending tick accounting. A successful return means the controller accepted the request. It does not mean the target has handled it.

The scheduler makes at most three delivery attempts. Exhaustion leaves the published reschedule request intact and increments `kick_failure_count`. Later activity can still bring the target through the common interrupt-exit path.

The transport differs by architecture:

- x86_64 sends LAPIC wake vector `0xfe`
- AArch64 sends scheduler SGI 1 and issues `sev`
- RISC-V sends an SBI IPI to the target hart
- LoongArch sends a wake action through the IPI mailbox

The handlers acknowledge or clear their architecture-specific event. They do not switch context directly. Common exception return calls `sched_handle_interrupt_exit()`, which owns the scheduling decision.

## Idle interaction

`hal_cpu_park()` uses `hlt`, `wfe`, `wfi`, or `idle 0` according to the architecture for permanent and fatal parking. Ordinary scheduler idle uses `hal_cpu_idle()` on every CPU. The scheduler masks IRQs, verifies its run queue is still empty, then hands off to this primitive. It then waits with IRQs masked and enable them after the wait has resumed for a pending interrupt. Thus a remote kick either makes work visible before the check or remains pending until idle is entered. AArch64 scheduler SGIs also issue `sev` for event-based wake users outside this idle path.

## Invariants and limits

- Remote work is published before `hal_cpu_kick()` is called.
- A kick is only a wake request. Scheduler state remains owned by the target CPU.
- Failed kick delivery does not roll back queued work.
- Periodic delivery is global rather than per CPU in the current interface.
- Normal tick processing depends on bootstrap-CPU timer delivery and successful remote kicks.

## Tests

`test/sched/preemption.c` covers local preemption and target-side remote tick consumption. `test/sched/statistics.c` covers multi-interval accounting. `test/sched/sleep_interrupt.c` covers deadline wakeup and source loss. `test/sched/placement.c` covers remote enqueue, transient kick failure, bounded retries, retained reschedule state, and failure accounting. `kernel/test/selftests/cpu.c` exercises real remote dispatch and cross-CPU synchronization. Timer-backed waits are also exercised by the scheduler and synchronization selftests.
