# Scheduling and preemption

## Per-CPU state and run queues

`sched_init()` in `core/threading/sched.c` creates one `struct sched_cpu_state` for each CPU in the discovered topology, up to `SCHED_MAX_CPU_COUNT`, which is 64. Each state contains a spinlock-protected run queue, an embedded idle thread, pending remote-tick accounting, and statistics. Current-thread publication, reschedule requests, context-switch progress, and deferred reaping belong to the corresponding `struct cpu`.

The run queue is an intrusive list implemented by `run_queue_*()` in `core/threading/thread.c`. It is sorted by descending effective priority. Threads with equal priority retain FIFO order. Enqueued threads are marked `READY`, and `THREAD_FLAG_QUEUED` rejects duplicate membership.

`sched_make_runnable()` chooses a CPU, marks the thread ready, enqueues it, and requests rescheduling if it outranks the current non-idle thread. A remote target receives up to three kick attempts. Exhausted delivery attempts leave the request pending and increment the target scheduler state's kick-failure counter.

## CPU placement and affinity

Placement uses the following order in `sched_target_cpu_for_thread()`:

1. A nonnull `preferred_cpu` is selected if its scheduler has started and published a current thread.
2. Otherwise the scheduler chooses the started CPU with the smallest effective load. Load is run-queue depth plus one for a non-idle current thread.
3. Equal loads prefer the thread's previous CPU, then the current CPU, then the bootstrap processor, then the first candidate.

`preferred_cpu` overrides load balancing while that CPU is started. If it is missing or has not started, admission falls back to the least-loaded started CPU. There is no mask, migration API, load-balancing pass, or work stealing. A queued thread remains on its selected run queue until it runs or is removed by a wait or lifecycle transition.

## Dispatch

`sched_dispatch_next()` performs dispatch on the current CPU. Individual run-queue operations take the queue lock, but no single scheduler lock is held across address-space activation and the entire context switch.

1. It completes any deferred finalization from an older switch.
2. It dequeues the highest-priority runnable thread or selects the CPU's idle descriptor.
3. If the address space differs, it calls `address_space_activate()`. A kernel thread and the idle thread use the kernel address space.
4. Activation failure requeues the selected thread. If the previous running thread had been temporarily queued for yield or preemption, it is restored as current.
5. The selected thread becomes `RUNNING` and supplies the architecture kernel entry stack. `thread_mark_running()` replenishes the timeslice only if its remaining count is zero. The default slice length is four ticks.
6. If the previous thread is `EXITING`, it is recorded in the CPU's deferred-reap slot before `hal_cpu_context_switch()`.
7. Once execution is on the new stack, `sched_complete_context_switch()` clears the in-progress marker and finalizes the old descriptor.

The switch itself saves preserved integer state and eager FP or SIMD state. x86 uses FXSAVE state and switches the process I/O bitmap. AArch64 saves FP and SIMD state. RISC-V also saves vector state and currently requires a 16-byte vector register length. LoongArch saves LASX state.

`test/sched/dispatch.c` covers priority and equal-priority ordering. Its activation-failure cases verify restoration of the current descriptor. `test/sched/lifecycle.c` verifies that reaping occurs only after the switch.

## Yield and preemption

`sched_yield()` requeues a normal running thread on its current CPU and dispatches. Because equal priorities are FIFO, yield rotates equal-priority peers. If there is no other runnable thread, the same thread is selected again.

The default slice is four local scheduler ticks. `sched_tick()` advances by one, while `sched_tick_advance()` applies every interval represented by delayed timer delivery. The scheduler increments the global tick counter, expires timed waits, and charges the current thread's slice by that count. Slice expiry requests a switch only when the run-queue head has priority greater than or equal to the current thread. A strictly higher-priority newly runnable thread requests a switch without waiting for slice expiry.

Timer and kick handlers do not switch immediately in arbitrary interrupt code. `sched_handle_interrupt_exit()` consumes pending remote ticks, observes the reschedule flag, requeues an eligible current thread, and dispatches before the architecture restores the interrupted frame.

The bootstrap timer path calls `sched_tick_remote_advance()` for other online CPUs with the elapsed interval count. If the published activity is idle, the source accounts the idle ticks directly and skips the kick unless a reschedule request or older pending ticks remain. Otherwise it publishes pending ticks and requests the same bounded HAL kick sequence used for runnable work. The target consumes pending ticks at its own interrupt exit, keeping timeslice and current-thread state local.

There is no scheduler policy for dynamic base-priority changes. `sched_set_thread_effective_priority()` exists for mutex inheritance and reorders a ready thread when needed.

## Idle execution

`sched_start_cpu()` installs the embedded idle descriptor as current. Each CPU's scheduler idle loop masks local interrupts, checks its run queue, and uses `hal_cpu_idle()` when no runnable thread is available.

The idle descriptor has minimum priority, no allocated kernel stack, and cannot be joined, detached, canceled, blocked, or reaped. CPU bootstrap and scheduler startup integration are described in [kernel initialization](../../kernel/initialization.md).

Relevant tests are `test/sched/placement.c`, `test/sched/preemption.c`, `test/sched/run_queue.c`, `test/sched/statistics.c`, `test/syscall/thread.c`, and the scheduler and CPU kernel selftests in `kernel/test/selftests/`.
