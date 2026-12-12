#include <libc/stdlib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <base/heap.h>
#include <base/startup.h>
#include <boot/info.h>
#include <boot/protocol.h>
#include <firmware/init.h>
#include <hal/clock.h>
#include <hal/cpu.h>
#include <hal/hcf.h>
#include <hal/interrupts.h>
#include <hal/serial.h>
#include <core/address_space.h>
#include <core/capability.h>
#include <core/cpu.h>
#include <core/dma.h>
#include <core/interrupt.h>
#include <core/kthread.h>
#include <core/pmm.h>
#include <core/process.h>
#include <core/process_domain.h>
#include <core/sched.h>
#include <core/time.h>
#include <core/uthread.h>
#include <kernel/boot_diagnostics.h>
#include <kernel/capability.h>
#include <kernel/cmdline.h>
#include <kernel/cpu_boot.h>
#include <kernel/crash.h>
#include <kernel/elf_loader.h>
#include <kernel/trace.h>

#include "capability/kernel_resource.h"
#include "capability/memory_allocator.h"

#if KERNEL_SELFTESTS_ENABLED
#include "../test/selftest.h"
#endif

extern uint8_t stack_bottom[];
extern uint8_t stack_top[];

__attribute__((noreturn))
static void boot_fail(const char* message) {
	printf("%s\n", message);
	hcf();
}

#define KERNEL_TIMER_HZ 100u
#define KERNEL_DIAGNOSTICS_INTERVAL_MS 1000u

static uint32_t boot_timer_frequency_hz;
static bool boot_diagnostics_enabled;

static const char* kernel_elf_load_result_string(enum kernel_elf_load_result result) {
	switch (result) {
	case KERNEL_ELF_LOAD_OK:
		return "ok";
	case KERNEL_ELF_LOAD_INVALID_ARGUMENTS:
		return "invalid arguments";
	case KERNEL_ELF_LOAD_BAD_FORMAT:
		return "bad format";
	case KERNEL_ELF_LOAD_UNSUPPORTED:
		return "unsupported";
	case KERNEL_ELF_LOAD_NO_MEMORY:
		return "no memory";
	case KERNEL_ELF_LOAD_MAP_FAILED:
		return "map failed";
	case KERNEL_ELF_LOAD_COPY_FAILED:
		return "copy failed";
	case KERNEL_ELF_LOAD_START_FAILED:
		return "start failed";
	}
	return "unknown";
}

static bool kernel_launch_init_process(void) {
	const struct boot_module* module;
	struct kernel_elf_process loaded = {0};
	struct init_startup_info* startup = NULL;
	struct uthread* main_thread;
	struct process_thread_params thread_params;
	enum kernel_elf_load_result load_result;
	enum process_thread_spawn_result start_result;
	cap_id_t kernel_resources_cap;
	cap_id_t memory_allocator_cap;
	size_t init_argc;
	size_t init_argv_size;
	size_t startup_size;

	module = boot_module_lookup("init.elf");
	if (module == NULL) {
		printf("kernel: init.elf module not found\n");
		return false;
	}

	load_result = kernel_elf_load_process(module, "init", process_domain_root(), &loaded);
	if (load_result != KERNEL_ELF_LOAD_OK) {
		printf("kernel: init ELF load failed: %s\n", kernel_elf_load_result_string(load_result));
		return false;
	}
	kernel_resources_cap = kernel_capability_resources_grant(process_pid(loaded.process));
	if (kernel_resources_cap == CAP_ID_INVALID) {
		(void)process_destroy(loaded.process);
		printf("kernel: init kernel-resources capability grant failed\n");
		return false;
	}
	memory_allocator_cap = kernel_memory_allocator_grant_root(process_pid(loaded.process));
	if (memory_allocator_cap == CAP_ID_INVALID) {
		(void)process_destroy(loaded.process);
		printf("kernel: init MemoryAllocator capability grant failed\n");
		return false;
	}

	if (!kernel_cmdline_userspace_arguments(NULL, 0u, &init_argc, &init_argv_size) || init_argc > UINT32_MAX ||
			init_argv_size > THREAD_START_ARG_MAX_SIZE - sizeof(*startup)) {
		(void)process_destroy(loaded.process);
		printf("kernel: invalid userspace command-line arguments\n");
		return false;
	}
	startup_size = sizeof(*startup) + init_argv_size;
	startup = calloc(1u, startup_size);
	if (startup == NULL) {
		(void)process_destroy(loaded.process);
		printf("kernel: init startup allocation failed\n");
		return false;
	}
	*startup = (struct init_startup_info){
		.size = (uint32_t)startup_size,
		.heap_base = loaded.heap_base,
		.heap_size = loaded.heap_size,
		.memory_allocator_cap = memory_allocator_cap,
		.kernel_resources_cap = kernel_resources_cap,
		.argc = (uint32_t)init_argc,
		.argv_offset = init_argc == 0u ? 0u : (uint32_t)sizeof(*startup),
		.argv_size = (uint32_t)init_argv_size,
	};
	if (init_argc != 0u &&
			!kernel_cmdline_userspace_arguments((char*)(startup + 1), init_argv_size, &init_argc, &init_argv_size)) {
		free(startup);
		(void)process_destroy(loaded.process);
		printf("kernel: userspace command-line serialization failed\n");
		return false;
	}
	thread_params = (struct process_thread_params){
		.name = "init/main",
		.user_entry = loaded.entry,
		.arg_data = startup,
		.arg_size = startup_size,
		.user_stack_size = UTHREAD_DEFAULT_USER_STACK_SIZE,
		.preferred_cpu = NULL,
		.detached = false,
	};
	main_thread = NULL;
	start_result = process_start_main_thread(loaded.process, &main_thread, &thread_params);
	free(startup);
	if (start_result != PROCESS_THREAD_SPAWN_OK) {
		(void)process_destroy(loaded.process);
		printf("kernel: init thread start failed: %u\n", (unsigned)start_result);
		return false;
	}

	if (boot_diagnostics_enabled) {
		printf("kernel: launched init pid=%llu entry=%p thread=%llu\n",
				(unsigned long long)process_pid(loaded.process),
				(void*)loaded.entry,
				(unsigned long long)uthread_id(main_thread));
	}
	return true;
}

#if KERNEL_SELFTESTS_ENABLED
static void kernel_selftest_runner_entry(void* arg) {
	(void)arg;

	if (!kernel_selftests_run()) {
		boot_fail("kernel: selftests failed");
	}
}

static void kernel_run_selftests(void) {
	struct kthread* worker = NULL;
	struct cpu* cpu = cpu_current();
	enum kthread_spawn_result result;
	thread_exit_code_t exit_code;

	result = kthread_spawn_on_cpu(&worker, "selftest/runner", kernel_selftest_runner_entry, NULL, cpu);
	if (result != KTHREAD_SPAWN_OK) {
		boot_fail("kernel: selftest runner spawn failed");
	}

	/*
	 * kernel_main still runs through the bootstrap CPU's idle scheduler
	 * context, which cannot block on a join queue. Yield cooperatively until
	 * the runner has completed the deferred EXITING -> ZOMBIE transition.
	 */
	while (!thread_is_reap_safe(&worker->thread)) {
		sched_yield();
	}

	if (!kthread_join(worker, &exit_code)) {
		boot_fail("kernel: selftest runner join failed");
	}
	if (exit_code != 0u) {
		boot_fail("kernel: selftest runner exited with failure");
	}
	if (!kthread_destroy(worker)) {
		boot_fail("kernel: selftest runner reclaim failed");
	}
	printf("selftest: runner reclaimed\n");
}
#endif

static void boot_ap_wait_tick(void* ctx, uint64_t elapsed_ticks) {
	(void)ctx;
	if (elapsed_ticks == 0u) boot_fail("kernel: AP wait clock failed");
	kernel_cpu_boot_wait_advance(elapsed_ticks);
}

static void boot_clock_tick(void* ctx, uint64_t elapsed_ticks) {
	(void)ctx;
	if (elapsed_ticks == 0u) {
		printf("kernel: periodic clock lost\n");
		sched_timer_unavailable();
		return;
	}

	dma_fault_poll();
	sched_tick_advance(elapsed_ticks);
	for (size_t i = 0; i < cpu_count(); i++) {
		struct cpu* cpu = cpu_by_index(i);

		if (cpu == NULL || cpu == cpu_current() || cpu_state_get(cpu) != CPU_STATE_ONLINE) continue;
		sched_tick_remote_advance(cpu, elapsed_ticks);
	}
}

static void kernel_diagnostics_entry(void* arg) {
	(void)arg;

	kernel_boot_diagnostics_scheduler_report(sched_tick_count(), boot_timer_frequency_hz);

	for (;;) {
		if (!kthread_sleep_ms(KERNEL_DIAGNOSTICS_INTERVAL_MS)) return;

		kernel_boot_diagnostics_scheduler_report(sched_tick_count(), boot_timer_frequency_hz);
	}
}

static void boot_start_diagnostics_reporter(void) {
	enum kthread_spawn_result result;

	if (!boot_diagnostics_enabled || boot_timer_frequency_hz == 0u) return;
	result = kthread_spawn_detached("kernel/diagnostics", kernel_diagnostics_entry, NULL);
	if (result != KTHREAD_SPAWN_OK) printf("scheduler: diagnostics thread unavailable\n");
}

static void boot_start_timer_counter(void) {
	if (!hal_clock_start(KERNEL_TIMER_HZ, boot_clock_tick, NULL)) {
		printf("kernel: boot clock unavailable\n");
		sched_timer_unavailable();
	}
	else {
		boot_timer_frequency_hz = hal_clock_frequency();
		if (boot_timer_frequency_hz == 0u) {
			printf("kernel: boot clock frequency unavailable\n");
			hal_clock_stop();
			sched_timer_unavailable();
		}
	}
	if (!time_monotonic_init()) printf("kernel: monotonic clock unavailable\n");
}

static void kernel_init_memory(const struct mem_range* memory_map, size_t range_count, uintptr_t direct_map_offset) {
	struct pmm_memory_range pmm_memory_map[range_count];

	for (size_t i = 0u; i < range_count; i++) {
		pmm_memory_map[i] = (struct pmm_memory_range){
			.address = memory_map[i].base,
			.size = memory_map[i].length,
			.usable = memory_map[i].type == MEM_RANGE_USABLE,
		};
	}

	if (!pmm_init(pmm_memory_map, range_count, direct_map_offset)) {
		boot_fail("kernel: pmm_init failed");
	}

	if (!address_space_init()) {
		boot_fail("kernel: address_space_init failed");
	}

	if (!heap_init()) {
		boot_fail("kernel: heap_init failed");
	}

	if (!dma_init()) {
		boot_fail("kernel: dma_init failed");
	}
}

__attribute__((noreturn))
void kernel_main(void) {
	const struct boot_info* info;

	if (!boot_init()) {
		hal_serial_init();
		boot_fail("kernel: boot_init failed");
	}

	info = boot_info_get();
	if (info == NULL || info->memory_map == NULL || info->memory_map_count == 0u) {
		boot_fail("kernel: boot information unavailable");
	}
	if (!firmware_init(info)) boot_fail("kernel: firmware initialization failed");

	hal_serial_init();

	if (!kernel_cpu_boot_init((uintptr_t)stack_bottom, (uintptr_t)stack_top)) {
		boot_fail("kernel: kernel_cpu_boot_init failed");
	}
	kernel_cpu_boot_bind_current(cpu_bsp());
	(void)cpu_set_state(cpu_bsp(), CPU_STATE_STARTING);

	boot_diagnostics_enabled = kernel_boot_diagnostics_enabled();
	if (boot_diagnostics_enabled) {
		printf("kernel: entering kernel_main\n");
		kernel_boot_diagnostics_framebuffer();
		kernel_boot_diagnostics_device_tree();
		kernel_boot_diagnostics_memory_map(info->memory_map, info->memory_map_count);
		kernel_boot_diagnostics_modules();
	}
	kernel_init_memory(info->memory_map, info->memory_map_count, info->direct_map_offset);
	if (!firmware_retain()) boot_fail("kernel: firmware storage retention failed");
	kernel_crash_publish_system_metadata();

	if (!hal_interrupts_init_global()) {
		boot_fail("kernel: hal_interrupts_init_global failed");
	}
	if (!hal_interrupts_init_local(cpu_current())) {
		boot_fail("kernel: hal_interrupts_init_local failed");
	}
	if (!interrupt_init()) boot_fail("kernel: interrupt core initialization failed");
	irq_enable_local();
	(void)cpu_set_state(cpu_current(), CPU_STATE_ONLINE);

	if (boot_diagnostics_enabled) {
		kernel_boot_diagnostics_memory_summary();
		kernel_boot_diagnostics_iommus();
	}
	if (boot_cpu_mp_supported() && cpu_count() > 1u && !hal_cpu_prepare_smp()) {
		boot_fail("kernel: hal_cpu_prepare_smp failed");
	}
	if (!boot_cpu_mp_supported()) {
		printf("kernel: SMP boot hooks unavailable on this platform, continuing with the BSP only\n");
	}
	if (!sched_init()) {
		boot_fail("kernel: sched_init failed");
	}
	hal_clock_init();
	if (!sched_start_cpu(cpu_current())) {
		boot_fail("kernel: sched_start_cpu failed for bootstrap processor");
	}
	bool ap_wait_clock_running = false;
	if (boot_cpu_mp_supported() && cpu_count() > 1u) {
		ap_wait_clock_running = hal_clock_start(KERNEL_TIMER_HZ, boot_ap_wait_tick, NULL);
		if (!ap_wait_clock_running) boot_fail("kernel: AP wait clock unavailable");
	}
	if (!kernel_cpu_boot_start_aps(ap_wait_clock_running ? hal_clock_frequency() : KERNEL_TIMER_HZ)) {
		boot_fail("kernel: kernel_cpu_boot_start_aps failed");
	}
	if (ap_wait_clock_running) hal_clock_stop();
	if (boot_diagnostics_enabled)
		printf("kernel: cpu topology %zu present, %zu online\n", cpu_count(), cpu_online_count());

	capability_init();
	if (!kernel_capability_init()) boot_fail("kernel: capability initialization failed");

#if KERNEL_SELFTESTS_ENABLED
	if (kernel_selftests_requested()) {
		kernel_run_selftests();
	}
#endif

	boot_start_timer_counter();
	if (kernel_cmdline_option_enabled("kernel.trace") && !kernel_trace_init()) {
		printf("ktrace: initialization failed\n");
	}

	if (!kernel_launch_init_process()) {
		boot_fail("kernel: init launch failed");
	}
	if (kernel_cmdline_option_enabled("kernel.trace") && !kernel_trace_start_autostop()) {
		printf("ktrace: automatic stop unavailable\n");
	}
	boot_start_diagnostics_reporter();

	sched_enter_idle();
}
