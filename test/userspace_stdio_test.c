#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <base/syscall.h>

#include <protocol/filesystem.h>
#include <runtime/filesystem.h>
#include <runtime/registry.h>
#include <runtime/vfs.h>

static pthread_mutex_t mock_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t mock_condition = PTHREAD_COND_INITIALIZER;
static bool first_read_entered;
static bool release_first_read;
static size_t read_calls;
static size_t dropped_capabilities;
static size_t open_calls;

size_t runtime_stdio_active_operations(FILE* stream);
bool runtime_stdio_is_closing(FILE* stream);

static struct filesystem_call_result filesystem_success(void) {
	return (struct filesystem_call_result){
		.status = FILESYSTEM_STATUS_OK,
		.transport_status = SYSCALL_STATUS_OK,
	};
}

syscall_status_t cap_drop(cap_id_t cap) {
	(void)cap;
	__atomic_add_fetch(&dropped_capabilities, 1u, __ATOMIC_RELEASE);
	return SYSCALL_STATUS_OK;
}

cap_id_t filesystem_get_working_directory(void) {
	return 1u;
}

bool filesystem_relative_path_valid(const void* path, size_t path_size) {
	return path != NULL && path_size != 0u;
}

bool vfs_absolute_path_valid(const void* path, size_t path_size) {
	return path != NULL && path_size != 0u;
}

struct registry_call_result registry_acquire(
		const struct registry_protocol_query* query, const char* service, struct registry_service_handle* out_handle) {
	(void)query;
	(void)service;
	if (out_handle != NULL) out_handle->capability = 2u;
	return (struct registry_call_result){
		.status = REGISTRY_STATUS_OK,
		.transport_status = SYSCALL_STATUS_OK,
	};
}

static struct filesystem_call_result open_file(struct filesystem_node_handle* out_node) {
	if (out_node != NULL) {
		out_node->capability = 42u;
		out_node->info = (struct filesystem_node_info){
			.type = FILESYSTEM_NODE_FILE,
			.size = 0u,
		};
	}
	return filesystem_success();
}

struct filesystem_call_result filesystem_directory_open(cap_id_t directory_cap, const void* path, size_t path_size,
		cap_rights_t rights, struct filesystem_node_handle* out_node) {
	(void)directory_cap;
	(void)path;
	(void)path_size;
	(void)rights;
	open_calls++;
	return open_file(out_node);
}

struct filesystem_call_result filesystem_directory_create_file(cap_id_t directory_cap, const void* path,
		size_t path_size, cap_rights_t rights, struct filesystem_node_handle* out_node) {
	return filesystem_directory_open(directory_cap, path, path_size, rights, out_node);
}

struct filesystem_call_result vfs_open(cap_id_t vfs_cap, const void* path, size_t path_size, cap_rights_t rights,
		struct filesystem_node_handle* out_node) {
	return filesystem_directory_open(vfs_cap, path, path_size, rights, out_node);
}

struct filesystem_call_result vfs_create_file(cap_id_t vfs_cap, const void* path, size_t path_size, cap_rights_t rights,
		struct filesystem_node_handle* out_node) {
	return filesystem_directory_open(vfs_cap, path, path_size, rights, out_node);
}

struct filesystem_call_result vfs_directory_open(cap_id_t directory_cap, const void* path, size_t path_size,
		cap_rights_t rights, struct filesystem_node_handle* out_node) {
	return filesystem_directory_open(directory_cap, path, path_size, rights, out_node);
}

struct filesystem_call_result vfs_directory_create_file(cap_id_t directory_cap, const void* path, size_t path_size,
		cap_rights_t rights, struct filesystem_node_handle* out_node) {
	return filesystem_directory_open(directory_cap, path, path_size, rights, out_node);
}

struct filesystem_call_result filesystem_file_info(cap_id_t file_cap, struct filesystem_node_info* out_info) {
	(void)file_cap;
	if (out_info != NULL) *out_info = (struct filesystem_node_info){.type = FILESYSTEM_NODE_FILE};
	return filesystem_success();
}

struct filesystem_call_result filesystem_file_read(
		cap_id_t file_cap, uint64_t offset, void* buffer, size_t size, size_t* out_read) {
	size_t call;

	(void)file_cap;
	(void)offset;
	pthread_mutex_lock(&mock_lock);
	call = ++read_calls;
	if (call == 1u) {
		first_read_entered = true;
		pthread_cond_broadcast(&mock_condition);
		while (!release_first_read) pthread_cond_wait(&mock_condition, &mock_lock);
	}
	pthread_mutex_unlock(&mock_lock);
	if (size != 0u) ((uint8_t*)buffer)[0] = (uint8_t)call;
	if (out_read != NULL) *out_read = size == 0u ? 0u : 1u;
	return filesystem_success();
}

struct filesystem_call_result filesystem_file_write(
		cap_id_t file_cap, uint64_t offset, const void* data, size_t size, size_t* out_written) {
	(void)file_cap;
	(void)offset;
	(void)data;
	if (out_written != NULL) *out_written = size;
	return filesystem_success();
}

struct filesystem_call_result filesystem_file_resize(cap_id_t file_cap, uint64_t size) {
	(void)file_cap;
	(void)size;
	return filesystem_success();
}

syscall_status_t display_read(void* data, size_t capacity, size_t* out_read) {
	(void)data;
	(void)capacity;
	if (out_read != NULL) *out_read = 0u;
	return SYSCALL_STATUS_OK;
}

syscall_status_t display_write(const char* data, size_t length) {
	(void)data;
	(void)length;
	return SYSCALL_STATUS_OK;
}

syscall_status_t display_error_write(const char* data, size_t length) {
	(void)data;
	(void)length;
	return SYSCALL_STATUS_OK;
}

struct io_result {
	FILE* stream;
	size_t transferred;
	int close_result;
};

static void* read_one(void* argument) {
	struct io_result* result = argument;
	uint8_t byte;

	result->transferred = fread(&byte, 1u, 1u, result->stream);
	return NULL;
}

static void* close_file(void* argument) {
	struct io_result* result = argument;

	result->close_result = fclose(result->stream);
	return NULL;
}

static bool concurrent_close_waits_for_lock_waiters(void) {
	struct io_result first = {0};
	struct io_result second = {0};
	struct io_result closer = {0};
	pthread_t first_thread;
	pthread_t second_thread;
	pthread_t close_thread;
	FILE* stream = fopen("file", "r");

	if (stream == NULL) return false;
	first.stream = stream;
	second.stream = stream;
	closer.stream = stream;
	if (pthread_create(&first_thread, NULL, read_one, &first) != 0) return false;
	pthread_mutex_lock(&mock_lock);
	while (!first_read_entered) pthread_cond_wait(&mock_condition, &mock_lock);
	pthread_mutex_unlock(&mock_lock);
	if (pthread_create(&second_thread, NULL, read_one, &second) != 0) return false;
	while (runtime_stdio_active_operations(stream) != 2u) __asm__ volatile("" ::: "memory");
	if (pthread_create(&close_thread, NULL, close_file, &closer) != 0) return false;
	while (!runtime_stdio_is_closing(stream)) __asm__ volatile("" ::: "memory");
	if (__atomic_load_n(&dropped_capabilities, __ATOMIC_ACQUIRE) != 0u) return false;
	pthread_mutex_lock(&mock_lock);
	release_first_read = true;
	pthread_cond_broadcast(&mock_condition);
	pthread_mutex_unlock(&mock_lock);
	if (pthread_join(first_thread, NULL) != 0 || pthread_join(second_thread, NULL) != 0 ||
			pthread_join(close_thread, NULL) != 0)
		return false;
	return first.transferred == 1u && second.transferred == 1u && closer.close_result == 0 &&
	       __atomic_load_n(&dropped_capabilities, __ATOMIC_ACQUIRE) == 1u;
}

static bool flush_reports_stream_state(void) {
	FILE* output = fopen("file", "w");

	if (output == NULL || fflush(output) != 0 || fflush(NULL) != 0 || fclose(output) != 0) return false;
	clearerr(stdin);
	if (fflush(stdin) != EOF || ferror(stdin) == 0) return false;
	clearerr(stdin);
	return ferror(stdin) == 0;
}

static bool append_modes_are_rejected_before_open(void) {
	static const char* const append_modes[] = {"a", "ab", "a+", "ab+", "a+b"};
	size_t calls = open_calls;

	for (size_t i = 0u; i < sizeof(append_modes) / sizeof(append_modes[0]); i++) {
		if (fopen("file", append_modes[i]) != NULL) return false;
	}
	return open_calls == calls;
}

int main(void) {
	if (!concurrent_close_waits_for_lock_waiters()) return 1;
	if (!flush_reports_stream_state()) return 2;
	if (!append_modes_are_rejected_before_open()) return 3;
	return 0;
}
