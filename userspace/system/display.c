#include <stdbool.h>
#include <stddef.h>

#include <system/capability.h>
#include <runtime/stream.h>

static cap_id_t stdin_stream_cap = CAP_ID_INVALID;
static cap_id_t stdout_stream_cap = CAP_ID_INVALID;
static cap_id_t stderr_stream_cap = CAP_ID_INVALID;
static size_t standard_stream_users;
static bool standard_streams_locked;
static bool standard_streams_replacing;

static void standard_streams_lock(void) {
	while (__atomic_test_and_set(&standard_streams_locked, __ATOMIC_ACQUIRE)) __asm__ volatile("" ::: "memory");
}

static void standard_streams_unlock(void) {
	__atomic_clear(&standard_streams_locked, __ATOMIC_RELEASE);
}

static void standard_streams_wait_for_replacement(void) {
	for (;;) {
		standard_streams_lock();
		if (!standard_streams_replacing) return;
		standard_streams_unlock();
		__asm__ volatile("" ::: "memory");
	}
}

static cap_id_t standard_stream_acquire(cap_id_t* slot) {
	cap_id_t capability;

	standard_streams_wait_for_replacement();
	capability = *slot;
	if (capability != CAP_ID_INVALID && standard_stream_users == SIZE_MAX) capability = CAP_ID_INVALID;
	else if (capability != CAP_ID_INVALID) standard_stream_users++;
	standard_streams_unlock();
	return capability;
}

static void standard_stream_release(void) {
	standard_streams_lock();
	standard_stream_users--;
	standard_streams_unlock();
}

syscall_status_t display_exchange_standard_streams(cap_id_t stdin_cap, cap_id_t stdout_cap, cap_id_t stderr_cap,
		cap_id_t* out_stdin_cap, cap_id_t* out_stdout_cap, cap_id_t* out_stderr_cap) {
	if (out_stdin_cap == NULL || out_stdout_cap == NULL || out_stderr_cap == NULL || out_stdin_cap == out_stdout_cap ||
			out_stdin_cap == out_stderr_cap || out_stdout_cap == out_stderr_cap)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	standard_streams_wait_for_replacement();
	standard_streams_replacing = true;
	standard_streams_unlock();
	for (;;) {
		standard_streams_lock();
		if (standard_stream_users == 0u) break;
		standard_streams_unlock();
		__asm__ volatile("" ::: "memory");
	}
	*out_stdin_cap = stdin_stream_cap;
	*out_stdout_cap = stdout_stream_cap;
	*out_stderr_cap = stderr_stream_cap;
	stdin_stream_cap = stdin_cap;
	stdout_stream_cap = stdout_cap;
	stderr_stream_cap = stderr_cap;
	standard_streams_replacing = false;
	standard_streams_unlock();
	return SYSCALL_STATUS_OK;
}

static bool capability_retained(cap_id_t capability, cap_id_t stdin_cap, cap_id_t stdout_cap, cap_id_t stderr_cap) {
	return capability == CAP_ID_INVALID || capability == stdin_cap || capability == stdout_cap ||
	       capability == stderr_cap;
}

static void drop_replaced_capability(cap_id_t capability, syscall_status_t* status) {
	syscall_status_t drop_status = cap_drop(capability);

	if (*status == SYSCALL_STATUS_OK && drop_status != SYSCALL_STATUS_OK) *status = drop_status;
}

syscall_status_t display_set_standard_streams(cap_id_t stdin_cap, cap_id_t stdout_cap, cap_id_t stderr_cap) {
	cap_id_t old_stdin;
	cap_id_t old_stdout;
	cap_id_t old_stderr;
	syscall_status_t status = SYSCALL_STATUS_OK;

	(void)display_exchange_standard_streams(stdin_cap, stdout_cap, stderr_cap, &old_stdin, &old_stdout, &old_stderr);
	if (!capability_retained(old_stdin, stdin_cap, stdout_cap, stderr_cap))
		drop_replaced_capability(old_stdin, &status);
	if (old_stdout != old_stdin && !capability_retained(old_stdout, stdin_cap, stdout_cap, stderr_cap) &&
			old_stdout != CAP_ID_INVALID)
		drop_replaced_capability(old_stdout, &status);
	if (old_stderr != old_stdin && old_stderr != old_stdout &&
			!capability_retained(old_stderr, stdin_cap, stdout_cap, stderr_cap) && old_stderr != CAP_ID_INVALID)
		drop_replaced_capability(old_stderr, &status);
	return status;
}

void display_get_standard_streams(cap_id_t* out_stdin_cap, cap_id_t* out_stdout_cap, cap_id_t* out_stderr_cap) {
	standard_streams_wait_for_replacement();
	if (out_stdin_cap != NULL) *out_stdin_cap = stdin_stream_cap;
	if (out_stdout_cap != NULL) *out_stdout_cap = stdout_stream_cap;
	if (out_stderr_cap != NULL) *out_stderr_cap = stderr_stream_cap;
	standard_streams_unlock();
}

syscall_status_t display_read(void* data, size_t capacity, size_t* out_read) {
	cap_id_t stream_cap;
	syscall_status_t status;

	if (out_read != NULL) *out_read = 0u;
	stream_cap = standard_stream_acquire(&stdin_stream_cap);
	if (stream_cap == CAP_ID_INVALID) return SYSCALL_STATUS_UNAVAILABLE;
	status = stream_read(stream_cap, data, capacity, out_read);
	standard_stream_release();
	return status;
}

static syscall_status_t display_write_stream(cap_id_t stream_cap, const char* data, size_t length) {
	size_t offset = 0u;

	if (stream_cap == CAP_ID_INVALID) return SYSCALL_STATUS_UNAVAILABLE;
	if (length != 0u && data == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	while (offset < length) {
		size_t written = 0u;
		syscall_status_t status = stream_write(stream_cap, data + offset, length - offset, &written);
		if (status != SYSCALL_STATUS_OK) return status;
		if (written == 0u || written > length - offset) return SYSCALL_STATUS_FAILED;
		offset += written;
	}
	return SYSCALL_STATUS_OK;
}

syscall_status_t display_write(const char* data, size_t length) {
	cap_id_t stream_cap = standard_stream_acquire(&stdout_stream_cap);
	syscall_status_t status;

	if (stream_cap == CAP_ID_INVALID) return SYSCALL_STATUS_UNAVAILABLE;
	status = display_write_stream(stream_cap, data, length);
	standard_stream_release();
	return status;
}

syscall_status_t display_error_write(const char* data, size_t length) {
	cap_id_t stream_cap = standard_stream_acquire(&stderr_stream_cap);
	syscall_status_t status;

	if (stream_cap == CAP_ID_INVALID) return SYSCALL_STATUS_UNAVAILABLE;
	status = display_write_stream(stream_cap, data, length);
	standard_stream_release();
	return status;
}

#ifdef RUNTIME_CAPABILITY_STATE_TEST
bool display_test_replacing_standard_streams(void) {
	bool replacing;

	standard_streams_lock();
	replacing = standard_streams_replacing;
	standard_streams_unlock();
	return replacing;
}
#endif
