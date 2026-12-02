#pragma once

#include <stddef.h>

#include <base/cap.h>
#include <base/display.h>
#include <base/syscall.h>

/* Take ownership of standard Stream capabilities and drop grants that are no longer installed. */
syscall_status_t display_set_standard_streams(cap_id_t stdin_cap, cap_id_t stdout_cap, cap_id_t stderr_cap);

/* Atomically install Stream capabilities and transfer ownership of the previous IDs to the caller. */
syscall_status_t display_exchange_standard_streams(cap_id_t stdin_cap, cap_id_t stdout_cap, cap_id_t stderr_cap,
		cap_id_t* out_stdin_cap, cap_id_t* out_stdout_cap, cap_id_t* out_stderr_cap);

/* Read borrowed Stream capability IDs that remain valid until the next replacement. */
void display_get_standard_streams(cap_id_t* out_stdin_cap, cap_id_t* out_stdout_cap, cap_id_t* out_stderr_cap);

/* Read from the process standard input Stream. */
syscall_status_t display_read(void* data, size_t capacity, size_t* out_read);

/* Write all data to the process standard output Stream. */
syscall_status_t display_write(const char* data, size_t length);

/* Write all data to the process standard error Stream. */
syscall_status_t display_error_write(const char* data, size_t length);
