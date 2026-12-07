#include "clock.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <firmware/acpi.h>
#include <firmware/dt.h>
#include <hal/clock.h>
#include <core/lock.h>
#include <core/spinlock.h>

#define RISCV64_SIE_STIE (1ull << 5)
#define RISCV64_SCAUSE_INTERRUPT (1ull << 63)
#define RISCV64_SCAUSE_CODE_MASK ((1ull << 63) - 1u)
#define RISCV64_SCAUSE_SUPERVISOR_TIMER 5u

#define RISCV64_SBI_EID_TIME 0x54494d45ul
#define RISCV64_SBI_FID_SET_TIMER 0ul

#define ACPI_RHCT_TIMEBASE_FREQUENCY_OFFSET 40u
#define ACPI_RHCT_MIN_SIZE 56u

struct sbi_ret {
	long error;
	long value;
};

static hal_clock_handler_t clock_handler;
static void* clock_context;
static bool clock_initialized;
static bool clock_running;
static bool clock_sealed;
static uint32_t clock_frequency_hz;
static uint64_t clock_interval_ticks;
static uint64_t clock_next_deadline;
static uint64_t monotonic_frequency_hz;
static bool clock_from_acpi;
static struct spinlock clock_lock = SPINLOCK_INIT_CLASS("clock_lock", SPINLOCK_ORDER_CLOCK, SPINLOCK_FLAG_IRQSAVE);

static inline uint64_t read_time(void) {
	uint64_t value;
	__asm__ volatile("csrr %0, time" : "=r"(value));
	return value;
}

static uint64_t discover_dt_timebase_frequency(void) {
	struct dt_node node;
	struct dt_property property;
	uint64_t frequency;

	for (node = dt_node_child(dt_root()); dt_node_valid(node); node = dt_node_next(node)) {
		const char* name = dt_node_name(node);

		if (name == NULL || (strcmp(name, "cpus") != 0 && strncmp(name, "cpus@", 5u) != 0)) continue;
		if (!dt_node_property(node, "timebase-frequency", &property) || property.size != 4u ||
				!dt_property_read_cells(&property, 0u, 1u, &frequency) || frequency == 0u)
			return 0u;
		return frequency;
	}
	return 0u;
}

static uint64_t discover_acpi_timebase_frequency(void) {
	const struct acpi_sdt_header* rhct = acpi_table_next("RHCT", NULL);
	uint64_t frequency;

	if (rhct == NULL || rhct->length < ACPI_RHCT_MIN_SIZE) return 0u;
	memcpy(&frequency, (const uint8_t*)rhct + ACPI_RHCT_TIMEBASE_FREQUENCY_OFFSET, sizeof(frequency));
	if (frequency == 0u) return 0u;
	clock_from_acpi = true;
	return frequency;
}

static uint64_t discover_timebase_frequency(void) {
	uint64_t frequency = discover_dt_timebase_frequency();

	return frequency != 0u ? frequency : discover_acpi_timebase_frequency();
}

size_t riscv64_clock_acpi_consumed_tables(struct hal_acpi_consumed_table* tables, size_t capacity) {
	if (!clock_initialized) (void)discover_timebase_frequency();
	if (!clock_from_acpi) return 0u;
	if (tables != NULL && capacity != 0u) tables[0] = (struct hal_acpi_consumed_table){.signature = "RHCT"};
	return 1u;
}

static inline uint64_t read_sie(void) {
	uint64_t value;
	__asm__ volatile("csrr %0, sie" : "=r"(value));
	return value;
}

static inline void write_sie(uint64_t value) {
	__asm__ volatile("csrw sie, %0" : : "r"(value) : "memory");
}

static struct sbi_ret sbi_call1(unsigned long arg0, unsigned long fid, unsigned long eid) {
	register unsigned long a0 asm("a0") = arg0;
	register unsigned long a1 asm("a1");
	register unsigned long a6 asm("a6") = fid;
	register unsigned long a7 asm("a7") = eid;

	__asm__ volatile("ecall" : "+r"(a0), "=r"(a1) : "r"(a6), "r"(a7) : "memory", "a2", "a3", "a4", "a5");

	return (struct sbi_ret){
		.error = (long)a0,
		.value = (long)a1,
	};
}

static bool set_timer(uint64_t next_deadline) {
	struct sbi_ret ret = sbi_call1((unsigned long)next_deadline, RISCV64_SBI_FID_SET_TIMER, RISCV64_SBI_EID_TIME);
	return ret.error == 0;
}

static uint64_t program_next_deadline(void) {
	uint64_t elapsed_ticks = 1u;
	uint64_t now = read_time();

	if ((int64_t)(clock_next_deadline - now) <= 0) {
		elapsed_ticks = (now - clock_next_deadline) / clock_interval_ticks + 1u;
		clock_next_deadline += elapsed_ticks * clock_interval_ticks;
	}

	return set_timer(clock_next_deadline) ? elapsed_ticks : 0u;
}

void hal_clock_init(void) {
	struct irq_state state = spinlock_lock_irqsave(&clock_lock);

	if (clock_initialized) {
		spinlock_unlock_irqrestore(&clock_lock, state);
		return;
	}

	monotonic_frequency_hz = discover_timebase_frequency();
	clock_initialized = true;
	spinlock_unlock_irqrestore(&clock_lock, state);
}

uint64_t hal_clock_monotonic_frequency(void) {
	return __atomic_load_n(&monotonic_frequency_hz, __ATOMIC_ACQUIRE);
}

bool hal_clock_monotonic_counter(uint64_t* out_counter) {
	if (out_counter == NULL || hal_clock_monotonic_frequency() == 0u) return false;
	*out_counter = read_time();
	return true;
}

bool hal_clock_start(uint32_t frequency_hz, hal_clock_handler_t handler, void* ctx) {
	uint64_t interval_ticks;
	uint64_t sie;
	struct irq_state state = spinlock_lock_irqsave(&clock_lock);

	if (!clock_initialized || clock_sealed || frequency_hz == 0u || handler == NULL) {
		spinlock_unlock_irqrestore(&clock_lock, state);
		return false;
	}

	if (clock_running) {
		sie = read_sie();
		sie &= ~RISCV64_SIE_STIE;
		write_sie(sie);
		(void)set_timer(UINT64_MAX);
		clock_running = false;
		clock_frequency_hz = 0u;
		clock_interval_ticks = 0u;
		clock_next_deadline = 0u;
		clock_handler = NULL;
		clock_context = NULL;
	}

	if (monotonic_frequency_hz == 0u) {
		spinlock_unlock_irqrestore(&clock_lock, state);
		return false;
	}
	interval_ticks = monotonic_frequency_hz / frequency_hz;
	if (interval_ticks == 0u) interval_ticks = 1u;

	clock_handler = handler;
	clock_context = ctx;
	clock_interval_ticks = interval_ticks;
	clock_next_deadline = read_time() + clock_interval_ticks;
	clock_frequency_hz = (uint32_t)(monotonic_frequency_hz / clock_interval_ticks);
	clock_running = true;

	if (!set_timer(clock_next_deadline)) {
		sie = read_sie();
		sie &= ~RISCV64_SIE_STIE;
		write_sie(sie);
		(void)set_timer(UINT64_MAX);
		clock_running = false;
		clock_frequency_hz = 0u;
		clock_interval_ticks = 0u;
		clock_next_deadline = 0u;
		clock_handler = NULL;
		clock_context = NULL;
		spinlock_unlock_irqrestore(&clock_lock, state);
		return false;
	}

	sie = read_sie();
	sie |= RISCV64_SIE_STIE;
	write_sie(sie);

	spinlock_unlock_irqrestore(&clock_lock, state);
	return true;
}

bool hal_clock_seal(void) {
	struct irq_state state = spinlock_lock_irqsave(&clock_lock);
	bool success = clock_running && clock_frequency_hz != 0u;

	if (success) clock_sealed = true;
	spinlock_unlock_irqrestore(&clock_lock, state);
	return success;
}

uint32_t hal_clock_frequency(void) {
	uint32_t hz;
	struct irq_state state = spinlock_lock_irqsave(&clock_lock);

	hz = clock_frequency_hz;
	spinlock_unlock_irqrestore(&clock_lock, state);
	return hz;
}

void hal_clock_stop(void) {
	uint64_t sie;
	struct irq_state state = spinlock_lock_irqsave(&clock_lock);
	if (clock_sealed) {
		spinlock_unlock_irqrestore(&clock_lock, state);
		return;
	}

	if (!clock_initialized) {
		spinlock_unlock_irqrestore(&clock_lock, state);
		return;
	}

	sie = read_sie();
	sie &= ~RISCV64_SIE_STIE;
	write_sie(sie);
	(void)set_timer(UINT64_MAX);

	clock_running = false;
	clock_frequency_hz = 0u;
	clock_interval_ticks = 0u;
	clock_next_deadline = 0u;
	clock_handler = NULL;
	clock_context = NULL;
	spinlock_unlock_irqrestore(&clock_lock, state);
}

bool clock_handle_irq(const struct exception_frame* frame) {
	bool is_interrupt;
	hal_clock_handler_t handler;
	void* context;
	uint64_t code;
	uint64_t elapsed_ticks;

	if (!clock_running || clock_handler == NULL || frame == NULL) return false;

	is_interrupt = (frame->scause & RISCV64_SCAUSE_INTERRUPT) != 0;
	code = frame->scause & RISCV64_SCAUSE_CODE_MASK;
	if (!is_interrupt || code != RISCV64_SCAUSE_SUPERVISOR_TIMER) return false;

	handler = clock_handler;
	context = clock_context;
	elapsed_ticks = program_next_deadline();
	if (elapsed_ticks == 0u) {
		uint64_t sie = read_sie();

		write_sie(sie & ~RISCV64_SIE_STIE);
		clock_running = false;
		clock_frequency_hz = 0u;
		clock_interval_ticks = 0u;
		clock_next_deadline = 0u;
		clock_handler = NULL;
		clock_context = NULL;
	}
	handler(context, elapsed_ticks);
	return true;
}
