#include "test_support.h"

Test(sched, per_cpu_stats_track_sampled_kernel_idle_and_thread_time) {
	const struct thread_create_params worker_params = {
		.name = "worker",
		.entry = sched_test_thread_entry,
		.arg = NULL,
		.kernel_stack_base = 0x31d000u,
		.kernel_stack_top = 0x321000u,
		.preferred_cpu = NULL,
		.detached = false,
	};
	struct thread worker;
	struct sched_cpu_stats stats;

	init_bound_bootstrap_cpu();
	cr_assert(sched_init(), "sched_init failed");

	sched_tick();
	cr_assert(sched_start_cpu(cpu_current()), "sched_start_cpu failed");
	sched_tick();

	cr_assert(thread_init(&worker, &worker_params), "thread_init failed for worker thread");
	sched_set_current(cpu_current(), &worker);
	sched_tick();

	cr_assert(sched_get_cpu_stats(cpu_current(), &stats), "sched_get_cpu_stats failed");
	cr_assert_eq(stats.total_ticks, 3u, "per-CPU total tick accounting mismatch");
	cr_assert_eq(stats.kernel_ticks, 1u, "kernel tick accounting mismatch");
	cr_assert_eq(stats.idle_ticks, 1u, "idle tick accounting mismatch");
	cr_assert_eq(stats.thread_ticks, 1u, "thread tick accounting mismatch");

	reset_test_state();
}

Test(sched, per_cpu_stats_track_local_switch_preempt_and_yield_counts) {
	const struct thread_create_params first_params = {
		.name = "first",
		.entry = sched_test_thread_entry,
		.arg = NULL,
		.kernel_stack_base = 0x321000u,
		.kernel_stack_top = 0x325000u,
		.preferred_cpu = NULL,
		.detached = false,
	};
	const struct thread_create_params second_params = {
		.name = "second",
		.entry = sched_test_thread_entry,
		.arg = NULL,
		.kernel_stack_base = 0x325000u,
		.kernel_stack_top = 0x329000u,
		.preferred_cpu = NULL,
		.detached = false,
	};
	struct thread first;
	struct thread second;
	struct sched_cpu_stats stats;

	init_bound_bootstrap_cpu();
	cr_assert(sched_init(), "sched_init failed");
	cr_assert(sched_start_cpu(cpu_current()), "sched_start_cpu failed");

	cr_assert(thread_init(&first, &first_params), "thread_init failed for first thread");
	cr_assert(thread_init(&second, &second_params), "thread_init failed for second thread");
	sched_test_set_one_tick_timeslice(&first);
	sched_test_set_one_tick_timeslice(&second);

	cr_assert(sched_make_runnable(&first), "failed to make first thread runnable");
	sched_yield();
	cr_assert_eq(sched_current_thread(), &first, "first thread should dispatch after yield");

	cr_assert(sched_make_runnable(&second), "failed to make second thread runnable");
	sched_tick();
	cr_assert(sched_handle_interrupt_exit(), "interrupt exit should consume the pending reschedule");

	cr_assert(sched_get_cpu_stats(cpu_current(), &stats), "sched_get_cpu_stats failed");
	cr_assert_eq(stats.yield_count, 1u, "per-CPU yield counter mismatch");
	cr_assert_eq(stats.timeslice_preempt_count, 1u, "per-CPU preempt counter mismatch");
	cr_assert_eq(stats.context_switch_count, 2u, "per-CPU context switch counter mismatch");

	reset_test_state();
}

Test(sched, delayed_periodic_delivery_accounts_every_elapsed_tick) {
	const struct thread_create_params worker_params = {
		.name = "delayed_worker",
		.entry = sched_test_thread_entry,
		.arg = NULL,
		.kernel_stack_base = 0x329000u,
		.kernel_stack_top = 0x32d000u,
		.preferred_cpu = NULL,
		.detached = false,
	};
	struct thread worker;
	struct sched_cpu_stats stats;

	init_bound_bootstrap_cpu();
	cr_assert(sched_init(), "sched_init failed");
	cr_assert(sched_start_cpu(cpu_current()), "sched_start_cpu failed");
	cr_assert(thread_init(&worker, &worker_params), "thread_init failed for delayed worker");
	sched_set_current(cpu_current(), &worker);

	sched_tick_advance(7u);
	cr_assert_eq(sched_tick_count(), 7u, "global time must include every elapsed interval");
	cr_assert(sched_get_cpu_stats(cpu_current(), &stats), "sched_get_cpu_stats failed");
	cr_assert_eq(stats.total_ticks, 7u, "total accounting must include every elapsed interval");
	cr_assert_eq(stats.thread_ticks, 7u, "thread accounting must include every elapsed interval");

	reset_test_state();
}

Test(sched, remote_idle_ticks_do_not_kick_or_charge_the_next_thread) {
	struct cpu* bsp;
	struct cpu* ap;
	struct thread worker;
	struct sched_cpu_stats stats;

	sched_regression_init_dual_cpu(&bsp, &ap);
	hal_cpu_mock_reset_kicks();

	sched_tick_remote_advance(ap, 0u);
	sched_tick_remote_advance(ap, 7u);
	sched_tick_remote(ap);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 0u, "idle ticks must not kick the AP");
	cr_assert_eq(sched_tick_count(), 0u, "remote ticks must not advance global time");
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 8u);
	cr_assert_eq(stats.idle_ticks, 8u);
	cr_assert_eq(stats.thread_ticks, 0u);
	cr_assert_eq(stats.kernel_ticks, 0u);
	cr_assert(sched_get_cpu_stats(bsp, &stats));
	cr_assert_eq(stats.total_ticks, 0u, "remote accounting must not affect the BSP");

	sched_regression_init_thread(&worker, "idle_wake", 0x330000u, THREAD_PRIORITY_DEFAULT, ap, NULL);
	worker.timeslice_ticks = 4u;
	worker.timeslice_remaining = 4u;
	cr_assert(sched_make_runnable(&worker));
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 1u, "runnable work must still wake the AP");
	cpu_bind_current(ap);
	cr_assert(sched_handle_interrupt_exit());
	cr_assert_eq(sched_current_thread(), &worker);
	cr_assert_eq(worker.timeslice_remaining, 4u);
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 8u, "idle ticks must not be accounted twice at wakeup");

	cpu_bind_current(bsp);
	sched_tick_remote(ap);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 2u, "an active AP still needs a tick kick");
	cr_assert_eq(worker.timeslice_remaining, 4u, "the BSP must not charge the AP timeslice");
	cpu_bind_current(ap);
	cr_assert(!sched_handle_interrupt_exit());
	cr_assert_eq(worker.timeslice_remaining, 3u);
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 9u);
	cr_assert_eq(stats.idle_ticks, 8u);
	cr_assert_eq(stats.thread_ticks, 1u);

	sched_regression_reset();
}

Test(sched, remote_idle_tick_retries_failed_runnable_kick) {
	struct cpu* bsp;
	struct cpu* ap;
	struct thread worker;
	struct sched_cpu_stats stats;

	sched_regression_init_dual_cpu(&bsp, &ap);
	hal_cpu_mock_reset_kicks();
	hal_cpu_mock_fail_next_kicks(3u);
	sched_regression_init_thread(&worker, "idle_retry", 0x334000u, THREAD_PRIORITY_DEFAULT, ap, NULL);
	cr_assert(sched_make_runnable(&worker));
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 3u);
	cr_assert(sched_reschedule_pending(ap));

	sched_tick_remote_advance(ap, 5u);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 4u, "timer must retry an outstanding wake request");
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.idle_ticks, 5u);
	cr_assert_eq(stats.kick_failure_count, 1u);

	cpu_bind_current(ap);
	cr_assert(sched_handle_interrupt_exit());
	cr_assert_eq(sched_current_thread(), &worker);
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 5u);
	cr_assert_eq(stats.thread_ticks, 0u);

	sched_regression_reset();
}

Test(sched, remote_idle_tick_retries_older_pending_ticks) {
	struct cpu* bsp;
	struct cpu* ap;
	struct thread worker;
	struct sched_cpu_stats stats;

	sched_regression_init_dual_cpu(&bsp, &ap);
	sched_regression_init_thread(&worker, "pending_tick", 0x338000u, THREAD_PRIORITY_DEFAULT, ap, NULL);
	cpu_bind_current(ap);
	sched_set_current(ap, &worker);
	cpu_bind_current(bsp);
	hal_cpu_mock_reset_kicks();
	hal_cpu_mock_fail_next_kicks(3u);
	sched_tick_remote(ap);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 3u);

	/* Model the target returning to idle before consuming the older tick. */
	cpu_bind_current(ap);
	sched_set_current(ap, sched_idle_thread(ap));
	cpu_bind_current(bsp);
	sched_tick_remote(ap);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 4u, "older pending ticks must still be delivered");

	cpu_bind_current(ap);
	cr_assert(!sched_handle_interrupt_exit());
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 2u, "both ticks must be accounted exactly once");
	cpu_bind_current(bsp);
	sched_tick_remote(ap);
	cr_assert_eq(hal_cpu_mock_kick_count(ap), 4u, "quiet idle must stop receiving tick kicks");
	cr_assert(sched_get_cpu_stats(ap, &stats));
	cr_assert_eq(stats.total_ticks, 3u);

	sched_regression_reset();
}
