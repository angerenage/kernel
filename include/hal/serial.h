#pragma once

#include <stdbool.h>
#include <stddef.h>

/*
 * Early serial console used for boot logs and panic output.
 */

/* Initialize the boot console if the current platform exposes one. Safe to call more than once. */
bool hal_serial_init(void);

/* Report whether normal writes can use an initialized console. */
bool hal_serial_available(void);

/* Transmit one character within the normal bounded and serialized path. */
bool hal_serial_write_char(char ch);

/* Transmit an arbitrary byte range without interleaving another normal writer. */
bool hal_serial_write(const char* data, size_t length);

/* Transmit crash output without initialization, mapping, locking, or unbounded polling. */
bool hal_serial_write_emergency(const char* data, size_t length);
