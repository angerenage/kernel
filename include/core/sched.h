#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <core/thread.h>

struct cpu;

struct sched_stats {
	uint64_t context_switch_count;
	uint64_t timeslice_preempt_count;
	uint64_t yield_count;
	uint64_t kick_failure_count;
};

struct sched_cpu_stats {
	uint64_t total_ticks;
	uint64_t thread_ticks;
	uint64_t idle_ticks;
	uint64_t kernel_ticks;
	uint64_t context_switch_count;
	uint64_t timeslice_preempt_count;
	uint64_t yield_count;
	uint64_t kick_failure_count;
};

/* Completion reason returned by an explicitly interruptible blocking operation. */
enum sched_block_result {
	SCHED_BLOCK_FAILED = 0,
	SCHED_BLOCK_SIGNALED,
	SCHED_BLOCK_INTERRUPTED,
};

/*
 * Minimal per-CPU scheduler front-end.
 * Each CPU owns a run queue plus a permanently available idle thread.
 */

/* Create per-CPU scheduler state and one idle thread for every CPU in the topology. */
bool sched_init(void);

/* Attach the target CPU to its idle thread so the scheduler has a running thread baseline. */
bool sched_start_cpu(struct cpu* cpu);

/* Force the scheduler's current-thread pointer for a CPU and mark that thread running. */
void sched_set_current(struct cpu* cpu, struct thread* thread);

/* Return the thread currently associated with the running CPU. */
struct thread* sched_current_thread(void);

/* Return the always-present idle thread for a CPU. */
struct thread* sched_idle_thread(struct cpu* cpu);

/* Queue a runnable thread onto its preferred CPU, or the scheduler's default target when none is recorded. */
bool sched_make_runnable(struct thread* thread);

/* Remove a thread from its current CPU run queue before it begins running. */
bool sched_remove_runnable(struct thread* thread);

/* Update a thread's effective priority and reposition it if it is queued. */
void sched_set_thread_effective_priority(struct thread* thread, int32_t priority);

/* Yield the current CPU so another runnable thread may be dispatched. */
void sched_yield(void);

/* Ask the scheduler to preempt cpu at the next safe interrupt-exit point. */
void sched_request_reschedule(struct cpu* cpu);

/* Return whether cpu has a deferred preemption request pending. */
bool sched_reschedule_pending(const struct cpu* cpu);

/* Consume pending local scheduler ticks and any deferred preemption request on interrupt exit. */
bool sched_handle_interrupt_exit(void);

/* Finalize a switched-out EXITING thread when no context switch is in progress. */
void sched_finish_context_switch(void);

/* Mark a context switch complete, then finalize its switched-out thread. */
void sched_complete_context_switch(void);

/* Return the scheduler's monotonic tick counter. */
uint64_t sched_tick_count(void);

/* Block the current thread until tick_count reaches or exceeds deadline_tick. */
bool sched_sleep_until_tick(uint64_t deadline_tick);

/* Advance scheduler timers and wake any sleep-deadline waiters that are now due. */
void sched_tick(void);

/* Advance scheduler timers by elapsed_ticks in one operation. */
void sched_tick_advance(uint64_t elapsed_ticks);

/* Account one idle tick remotely, or publish a tick for the target to consume on interrupt exit. */
void sched_tick_remote(struct cpu* cpu);

/* Account elapsed idle ticks without a kick unless pending work needs one; otherwise publish ticks to the target. */
void sched_tick_remote_advance(struct cpu* cpu, uint64_t elapsed_ticks);

/* Fail every armed deadline wait and reject new ones after periodic clock loss. */
void sched_timer_unavailable(void);

/* Block the current thread on queue until another CPU or event source wakes it. */
void sched_block_current(struct thread_wait_queue* queue, enum thread_block_reason reason);

/*
 * Block the current thread on queue while the caller already holds queue->lock
 * via spinlock_lock_irqsave(). The caller must pass the saved irq state for
 * queue->lock so the scheduler can enqueue atomically before releasing it.
 */
bool sched_block_current_locked(
		struct thread_wait_queue* queue, enum thread_block_reason reason, struct irq_state queue_irq_state);

/*
 * Block on queue while allowing a queued userspace upcall to abort the wait.
 * The pending interrupt remains set until the upcall is delivered or purged.
 */
enum sched_block_result sched_block_current_interruptible_locked(
		struct thread_wait_queue* queue, enum thread_block_reason reason, struct irq_state queue_irq_state);

/*
 * Block the current thread on queue until another CPU wakes it or the scheduler
 * tick reaches deadline_tick.
 * Returns true when the thread was signaled via the
 * queue, or false when the timeout expired (or setup failed).
 */
bool sched_block_current_until_locked(struct thread_wait_queue* queue, enum thread_block_reason reason,
		uint64_t deadline_tick, struct irq_state queue_irq_state);

/* Wake one blocked waiter from queue and make it runnable again. */
bool sched_wake_one(struct thread_wait_queue* queue);

/* Wake every blocked waiter from queue and return the number of threads made runnable. */
size_t sched_wake_all(struct thread_wait_queue* queue);

/* Request userspace interruption and wake the target when its current wait is interruptible. */
bool sched_interrupt_thread(struct thread* thread);

/* Force a cancellation-pending thread out of any blocking wait so it can reach a cancellation point. */
void sched_cancel_thread(struct thread* thread);

/* Publish the current thread's final exit status, wake joiners, and never return. */
__attribute__((noreturn))
void sched_exit_current(thread_exit_code_t exit_code);

/* Return the current run-queue depth for a CPU. */
size_t sched_run_queue_depth(struct cpu* cpu);

/* Snapshot the scheduler counters used for debug visibility and tests. */
void sched_get_stats(struct sched_stats* out_stats);

/* Snapshot per-CPU scheduler accounting, or return false when cpu is not scheduler-managed. */
bool sched_get_cpu_stats(const struct cpu* cpu, struct sched_cpu_stats* out_stats);

/* Print a one-line debug dump of the scheduler counters. */
void sched_debug_dump(void);

/* Enter the CPU's idle loop and never return. */
__attribute__((noreturn))
void sched_enter_idle(void);
