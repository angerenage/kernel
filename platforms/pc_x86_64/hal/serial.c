#include "serial.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <firmware/acpi.h>
#include <hal/serial.h>

#include "utils.h"

#define LEGACY_COM1_BASE 0x3f8u
#define SERIAL_EMERGENCY_POLL_LIMIT 1000000u
#define SERIAL_NORMAL_POLL_LIMIT 1000000u

#define ACPI_SPCR_INTERFACE_TYPE_OFFSET 36u
#define ACPI_SPCR_GAS_OFFSET 40u
#define ACPI_SPCR_GAS_ADDRESS_OFFSET 44u
#define ACPI_SPCR_MIN_SIZE 52u
#define ACPI_GAS_SYSTEM_IO 1u

static bool serial_ready;
static bool serial_emergency_active;
static bool serial_normal_lock;
static uint16_t serial_port;
static bool serial_from_acpi;

static bool serial_find_acpi(uint16_t* out_port) {
	const struct acpi_sdt_header* spcr = acpi_table_next("SPCR", NULL);
	const uint8_t* bytes = (const uint8_t*)spcr;
	uint64_t address;

	if (spcr == NULL || spcr->length < ACPI_SPCR_MIN_SIZE || bytes[ACPI_SPCR_INTERFACE_TYPE_OFFSET] > 2u ||
			bytes[ACPI_SPCR_GAS_OFFSET] != ACPI_GAS_SYSTEM_IO || bytes[ACPI_SPCR_GAS_OFFSET + 2u] != 0u)
		return false;
	memcpy(&address, bytes + ACPI_SPCR_GAS_ADDRESS_OFFSET, sizeof(address));
	if (address == 0u || address > UINT16_MAX - 7u) return false;
	serial_from_acpi = true;
	*out_port = (uint16_t)address;
	return true;
}

static bool serial_discover(void) {
	if (serial_port != 0u) return true;
	if (!serial_find_acpi(&serial_port)) serial_port = LEGACY_COM1_BASE;
	return true;
}

size_t x86_64_serial_acpi_consumed_tables(struct hal_acpi_consumed_table* tables, size_t capacity) {
	if (!serial_from_acpi) return 0u;
	if (tables != NULL && capacity != 0u) tables[0] = (struct hal_acpi_consumed_table){.signature = "SPCR"};
	return 1u;
}

static inline bool serial_transmit_empty(void) {
	return (inb((uint16_t)(serial_port + 5u)) & 0x20u) != 0;
}

static inline void serial_relax(void) {
	__asm__ volatile("pause");
}

static bool serial_lock_acquire(void) {
	for (size_t attempt = 0u; attempt < SERIAL_NORMAL_POLL_LIMIT; attempt++) {
		bool expected = false;
		if (__atomic_compare_exchange_n(
					&serial_normal_lock, &expected, true, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
			return true;
		serial_relax();
	}
	return false;
}

static void serial_lock_release(void) {
	__atomic_store_n(&serial_normal_lock, false, __ATOMIC_RELEASE);
}

static bool serial_initialize_locked(void) {
	if (__atomic_load_n(&serial_ready, __ATOMIC_ACQUIRE)) return true;
	if (!serial_discover()) return false;

	if (!serial_from_acpi) {
		outb((uint16_t)(serial_port + 1u), 0x00); // Disable interrupts.
		outb((uint16_t)(serial_port + 3u), 0x80); // Enable DLAB.
		outb(serial_port, 0x03);                  // Set divisor to 3 (38400 baud).
		outb((uint16_t)(serial_port + 1u), 0x00); // High byte of divisor.
		outb((uint16_t)(serial_port + 3u), 0x03); // 8 bits, no parity, one stop bit.
		outb((uint16_t)(serial_port + 2u), 0xc7); // Enable and clear FIFOs.
		outb((uint16_t)(serial_port + 4u), 0x0b); // RTS/DSR and OUT2.
	}

	__atomic_store_n(&serial_ready, true, __ATOMIC_RELEASE);
	return true;
}

bool hal_serial_init(void) {
	bool result;

	if (!serial_lock_acquire()) return false;
	result = !__atomic_load_n(&serial_emergency_active, __ATOMIC_ACQUIRE) && serial_initialize_locked();
	serial_lock_release();
	return result;
}

bool hal_serial_available(void) {
	return __atomic_load_n(&serial_ready, __ATOMIC_ACQUIRE);
}

static bool serial_wait_tx_ready(void) {
	for (size_t attempt = 0u; attempt < SERIAL_NORMAL_POLL_LIMIT; attempt++) {
		if (__atomic_load_n(&serial_emergency_active, __ATOMIC_ACQUIRE)) return false;
		if (serial_transmit_empty()) return true;
		serial_relax();
	}
	return false;
}

bool hal_serial_write(const char* data, size_t length) {
	bool result = false;

	if (data == NULL && length != 0u) return false;
	if (!serial_lock_acquire()) return false;
	if (__atomic_load_n(&serial_emergency_active, __ATOMIC_ACQUIRE) || !serial_initialize_locked()) goto out;
	for (size_t i = 0u; i < length; i++) {
		if (!serial_wait_tx_ready()) goto out;
		if (__atomic_load_n(&serial_emergency_active, __ATOMIC_ACQUIRE)) goto out;
		outb(serial_port, (uint8_t)data[i]);
	}
	result = true;
out:
	serial_lock_release();
	return result;
}

bool hal_serial_write_char(char ch) {
	return hal_serial_write(&ch, 1u);
}

static bool serial_emergency_write_char(char ch) {
	for (size_t attempt = 0u; attempt < SERIAL_EMERGENCY_POLL_LIMIT; attempt++) {
		if (serial_transmit_empty()) {
			outb(serial_port, (uint8_t)ch);
			return true;
		}
		serial_relax();
	}
	return false;
}

bool hal_serial_write_emergency(const char* data, size_t length) {
	__atomic_store_n(&serial_emergency_active, true, __ATOMIC_RELEASE);
	if (data == NULL || !__atomic_load_n(&serial_ready, __ATOMIC_ACQUIRE)) return false;
	for (size_t i = 0u; i < length; i++) {
		if (data[i] == '\n' && !serial_emergency_write_char('\r')) return false;
		if (!serial_emergency_write_char(data[i])) return false;
	}
	return true;
}
