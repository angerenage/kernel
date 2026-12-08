#include <stddef.h>
#include <string.h>

#include <hal/cpu.h>
#include <core/cpu.h>

#include "cpu_mock.h"

static _Thread_local void* hosted_cpu_local_ptr;
static _Thread_local struct hal_cpu_fp_context hosted_fp_context;
static hal_cpu_mock_context_switch_hook_t hosted_context_switch_hook;
static hal_cpu_mock_kick_hook_t hosted_kick_hook;
static bool hosted_thread_context_init_result = true;
static size_t hosted_kick_count[64];
static size_t hosted_kick_failures_remaining;

uint64_t hal_cpu_boot_arch_id(void) {
	return 0u;
}

void* hal_cpu_local_current(void) {
	return hosted_cpu_local_ptr;
}

void hal_cpu_local_bind(void* ptr) {
	hosted_cpu_local_ptr = ptr;
}

bool hal_cpu_thread_context_init(struct thread_context* context, uintptr_t stack_base, uintptr_t stack_top,
		uintptr_t entry_pc, uintptr_t entry_arg) {
	if (!hosted_thread_context_init_result) return false;
	if (context == NULL || entry_pc == 0u || stack_top <= stack_base) return false;

	*context = (struct thread_context){
		.instruction_pointer = entry_pc,
		.stack_pointer = stack_top,
	};
	context->spill[0] = entry_arg;
	hal_cpu_fp_context_init(&context->fp_context);
	return true;
}

bool hal_cpu_fp_init(void) {
	hal_cpu_fp_context_init(&hosted_fp_context);
	return true;
}

void hal_cpu_fp_context_init(struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	memset(context, 0, sizeof(*context));
}

void hal_cpu_fp_context_save(struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	*context = hosted_fp_context;
}

void hal_cpu_fp_context_restore(const struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	hosted_fp_context = *context;
}

void hal_cpu_context_switch(struct thread_context* current, const struct thread_context* next) {
	if (current == NULL || next == NULL) return;
	hal_cpu_fp_context_save(&current->fp_context);
	hal_cpu_fp_context_restore(&next->fp_context);
	if (hosted_context_switch_hook != NULL) hosted_context_switch_hook(current, next);
}

bool hal_cpu_prepare_smp(void) {
	return true;
}

void hal_cpu_park(void) {
}

void hal_cpu_idle(void) {
}

bool hal_cpu_kick(const struct cpu* cpu) {
	if (cpu == NULL || cpu->index >= 64u) return false;

	hosted_kick_count[cpu->index]++;
	if (hosted_kick_failures_remaining != 0u) {
		hosted_kick_failures_remaining--;
		return false;
	}
	if (hosted_kick_hook != NULL) hosted_kick_hook(cpu);
	return true;
}

void hal_cpu_mock_set_context_switch_hook(hal_cpu_mock_context_switch_hook_t hook) {
	hosted_context_switch_hook = hook;
}

void hal_cpu_mock_set_kick_hook(hal_cpu_mock_kick_hook_t hook) {
	hosted_kick_hook = hook;
}

void hal_cpu_mock_set_thread_context_init_result(bool result) {
	hosted_thread_context_init_result = result;
}

void hal_cpu_mock_reset_kicks(void) {
	hosted_kick_failures_remaining = 0u;
	for (size_t i = 0; i < 64u; i++) {
		hosted_kick_count[i] = 0u;
	}
}

void hal_cpu_mock_fail_next_kicks(size_t count) {
	hosted_kick_failures_remaining = count;
}

size_t hal_cpu_mock_kick_count(const struct cpu* cpu) {
	if (cpu == NULL || cpu->index >= 64u) return 0u;

	return hosted_kick_count[cpu->index];
}
