#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <core/cpu.h>

/*
 * Higher-level CPU bring-up helpers layered on top of boot_cpu_* and the
 * core CPU topology code.
 */

/* Discover the boot CPU topology, assign application processor bootstrap stacks, and populate core cpu_topology state.
 */
bool kernel_cpu_boot_init(uintptr_t boot_stack_base, uintptr_t boot_stack_top);

/* Bind struct cpu to the running hardware thread and record whether cpu_current() resolves correctly afterward. */
void kernel_cpu_boot_bind_current(struct cpu* cpu);

/* Account periodic wakes used by the bounded AP startup handshake. */
void kernel_cpu_boot_wait_advance(uint64_t elapsed_ticks);

/* Start discovered application processors and exclude any that fail the bounded ONLINE handshake. */
bool kernel_cpu_boot_start_aps(uint32_t wait_frequency_hz);

/* Return whether a CPU successfully observed its own struct cpu pointer through the HAL CPU-local register. */
bool kernel_cpu_boot_current_pointer_ok(const struct cpu* cpu);

/* Return whether an application processor entered C on its assigned bootstrap stack. */
bool kernel_cpu_boot_stack_ok(const struct cpu* cpu);
