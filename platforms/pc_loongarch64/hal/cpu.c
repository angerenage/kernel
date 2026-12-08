#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <hal/cpu.h>
#include <core/cpu.h>

#include "interrupts/ipi.h"

#define LOONGARCH64_CSR_CPUID_MASK 0x7ffu

enum {
	LOONGARCH64_THREAD_STACK_ALIGNMENT = 16u,
	LOONGARCH64_THREAD_CTX_FP = 0,
	LOONGARCH64_THREAD_CTX_S0,
	LOONGARCH64_THREAD_CTX_S1,
	LOONGARCH64_THREAD_CTX_S2,
	LOONGARCH64_THREAD_CTX_S3,
	LOONGARCH64_THREAD_CTX_S4,
	LOONGARCH64_THREAD_CTX_S5,
	LOONGARCH64_THREAD_CTX_S6,
	LOONGARCH64_THREAD_CTX_S7,
};

extern bool loongarch64_fp_init(void);
extern void loongarch64_fp_context_save(void* context);
extern void loongarch64_fp_context_restore(const void* context);
extern void loongarch64_thread_context_switch(struct thread_context* current, const struct thread_context* next);
extern void loongarch64_thread_entry(void);

_Static_assert(
		HAL_CPU_THREAD_CONTEXT_SPILL_WORDS > LOONGARCH64_THREAD_CTX_S7, "loongarch64 thread spill area is too small");
_Static_assert(HAL_CPU_FP_CONTEXT_SIZE >= 1036u, "loongarch64 FP/LASX area is too small");

uint64_t hal_cpu_boot_arch_id(void) {
	uint64_t value;

	__asm__ volatile("csrrd %0, 0x20" : "=r"(value));
	return value & LOONGARCH64_CSR_CPUID_MASK;
}

void* hal_cpu_local_current(void) {
	uintptr_t value;

	__asm__ volatile("addi.d %0, $tp, 0" : "=r"(value));
	return (void*)value;
}

void hal_cpu_local_bind(void* ptr) {
	__asm__ volatile("addi.d $tp, %0, 0" : : "r"((uintptr_t)ptr) : "memory");
}

bool hal_cpu_thread_context_init(struct thread_context* context, uintptr_t stack_base, uintptr_t stack_top,
		uintptr_t entry_pc, uintptr_t entry_arg) {
	uintptr_t aligned_top;

	if (context == NULL || entry_pc == 0u || stack_top <= stack_base) return false;

	/*
	 * loongarch64_thread_context_switch restores $fp and $s0-$s7 before
	 * jumping into loongarch64_thread_entry, which moves $s1 -> $a0 and
	 * jumps to $s0. The LoongArch ABI requires a 16-byte-aligned stack.
	 */
	aligned_top = stack_top & ~((uintptr_t)LOONGARCH64_THREAD_STACK_ALIGNMENT - 1u);
	if (aligned_top <= stack_base) return false;

	*context = (struct thread_context){
		.instruction_pointer = (uintptr_t)loongarch64_thread_entry,
		.stack_pointer = aligned_top,
	};
	context->spill[LOONGARCH64_THREAD_CTX_S0] = entry_pc;
	context->spill[LOONGARCH64_THREAD_CTX_S1] = entry_arg;
	hal_cpu_fp_context_init(&context->fp_context);
	return true;
}

bool hal_cpu_fp_init(void) {
	return loongarch64_fp_init();
}

void hal_cpu_fp_context_init(struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	memset(context, 0, sizeof(*context));
}

void hal_cpu_fp_context_save(struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	loongarch64_fp_context_save(hal_cpu_fp_context_data(context));
}

void hal_cpu_fp_context_restore(const struct hal_cpu_fp_context* context) {
	if (context == NULL) return;
	loongarch64_fp_context_restore(hal_cpu_fp_context_const_data(context));
}

void hal_cpu_context_switch(struct thread_context* current, const struct thread_context* next) {
	if (current == NULL || next == NULL) return;
	hal_cpu_fp_context_save(&current->fp_context);
	hal_cpu_fp_context_restore(&next->fp_context);
	loongarch64_thread_context_switch(current, next);
}

bool hal_cpu_prepare_smp(void) {
	const struct cpu_topology* topology = cpu_topology_get();

	if (!loongarch64_ipi_supported() || topology == NULL || topology->cpus == NULL || topology->cpu_count == 0u)
		return false;
	for (size_t i = 0u; i < topology->cpu_count; i++) {
		if (topology->cpus[i].arch_id > LOONGARCH64_CSR_CPUID_MASK) return false;
	}
	return true;
}

void hal_cpu_park(void) {
	__asm__ volatile("idle 0" : : : "memory");
}

void hal_cpu_idle(void) {
	uint64_t crmd;

	/* IDLE resumes for pending interrupts with CRMD.IE clear; enable delivery only after waking. */
	__asm__ volatile("idle 0\n\tcsrrd %0, 0x0\n\tori %0, %0, 4\n\tcsrwr %0, 0x0" : "=&r"(crmd) : : "memory");
}

bool hal_cpu_kick(const struct cpu* cpu) {
	return loongarch64_ipi_send(cpu, LOONGARCH64_IPI_VECTOR_WAKE);
}
