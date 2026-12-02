#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/cap.h>
#include <base/syscall.h>

#include <system/display.h>
#include <runtime/filesystem.h>
#include <runtime/registry.h>
#include <runtime/stream.h>

static pthread_mutex_t test_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t test_condition = PTHREAD_COND_INITIALIZER;
static bool write_entered;
static bool release_write;
static cap_id_t dropped[32];
static size_t dropped_count;
static size_t registry_info_calls;
static process_id_t last_delegate_target;
static bool block_registry_call;
static bool registry_call_entered;
static bool release_registry_call;

bool display_test_replacing_standard_streams(void);
bool registry_test_replacing_capability(void);

static size_t drop_count(cap_id_t capability) {
	size_t count = 0u;

	pthread_mutex_lock(&test_lock);
	for (size_t index = 0u; index < dropped_count; index++)
		if (dropped[index] == capability) count++;
	pthread_mutex_unlock(&test_lock);
	return count;
}

syscall_status_t cap_drop(cap_id_t capability) {
	pthread_mutex_lock(&test_lock);
	if (dropped_count < sizeof(dropped) / sizeof(dropped[0])) dropped[dropped_count++] = capability;
	pthread_mutex_unlock(&test_lock);
	return SYSCALL_STATUS_OK;
}

syscall_status_t stream_read(cap_id_t stream_cap, void* data, size_t capacity, size_t* out_read) {
	(void)stream_cap;
	(void)data;
	(void)capacity;
	if (out_read != NULL) *out_read = 0u;
	return SYSCALL_STATUS_OK;
}

syscall_status_t stream_write(cap_id_t stream_cap, const void* data, size_t size, size_t* out_written) {
	(void)stream_cap;
	(void)data;
	pthread_mutex_lock(&test_lock);
	write_entered = true;
	pthread_cond_broadcast(&test_condition);
	while (!release_write) pthread_cond_wait(&test_condition, &test_lock);
	pthread_mutex_unlock(&test_lock);
	if (out_written != NULL) *out_written = size;
	return SYSCALL_STATUS_OK;
}

syscall_status_t cap_delegate(cap_id_t source, process_id_t target, cap_rights_t rights, cap_id_t* out_capability) {
	(void)source;
	(void)rights;
	last_delegate_target = target;
	if (out_capability != NULL) *out_capability = 300u;
	return SYSCALL_STATUS_OK;
}

syscall_status_t cap_revoke(cap_id_t capability, cap_rights_t rights) {
	(void)capability;
	(void)rights;
	return SYSCALL_STATUS_OK;
}

syscall_status_t cap_call(cap_id_t capability, const void* request, size_t request_size, void* response,
		size_t response_capacity, size_t* result_value) {
	const struct registry_request_header* header = request;

	(void)request_size;
	if (header == NULL || response == NULL || result_value == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	if (header->op == REGISTRY_OP_GET_INFO) {
		struct registry_get_info_response* info = response;

		if (response_capacity < sizeof(*info)) return SYSCALL_STATUS_FAILED;
		*info = (struct registry_get_info_response){
			.status = REGISTRY_STATUS_OK,
			.registry_pid = capability == 100u ? 1000u : 2000u,
		};
		*result_value = sizeof(*info);
		registry_info_calls++;
		return SYSCALL_STATUS_OK;
	}
	if (header->op == REGISTRY_OP_WATCH) {
		struct registry_watch_response* watch = response;

		if (response_capacity < sizeof(*watch)) return SYSCALL_STATUS_FAILED;
		pthread_mutex_lock(&test_lock);
		if (block_registry_call) {
			registry_call_entered = true;
			pthread_cond_broadcast(&test_condition);
			while (!release_registry_call) pthread_cond_wait(&test_condition, &test_lock);
		}
		pthread_mutex_unlock(&test_lock);
		*watch = (struct registry_watch_response){
			.status = REGISTRY_STATUS_OK,
			.subscription_id = 1u,
			.counter = 0u,
		};
		*result_value = sizeof(*watch);
		return SYSCALL_STATUS_OK;
	}
	return SYSCALL_STATUS_BAD_ARGUMENT;
}

static void* write_standard_output(void* argument) {
	syscall_status_t* result = argument;

	*result = display_write("x", 1u);
	return NULL;
}

static void* replace_standard_streams(void* argument) {
	syscall_status_t* result = argument;

	*result = display_set_standard_streams(3u, 4u, 4u);
	return NULL;
}

static bool standard_stream_replacement_waits_for_users(void) {
	pthread_t writer;
	pthread_t replacer;
	syscall_status_t write_status = SYSCALL_STATUS_FAILED;
	syscall_status_t replace_status = SYSCALL_STATUS_FAILED;
	cap_id_t previous_input;
	cap_id_t previous_output;
	cap_id_t previous_error;

	if (display_set_standard_streams(1u, 2u, 2u) != SYSCALL_STATUS_OK) return false;
	if (pthread_create(&writer, NULL, write_standard_output, &write_status) != 0) return false;
	pthread_mutex_lock(&test_lock);
	while (!write_entered) pthread_cond_wait(&test_condition, &test_lock);
	pthread_mutex_unlock(&test_lock);
	if (pthread_create(&replacer, NULL, replace_standard_streams, &replace_status) != 0) return false;
	while (!display_test_replacing_standard_streams()) __asm__ volatile("" ::: "memory");
	if (drop_count(1u) != 0u || drop_count(2u) != 0u) return false;
	pthread_mutex_lock(&test_lock);
	release_write = true;
	pthread_cond_broadcast(&test_condition);
	pthread_mutex_unlock(&test_lock);
	if (pthread_join(writer, NULL) != 0 || pthread_join(replacer, NULL) != 0) return false;
	if (write_status != SYSCALL_STATUS_OK || replace_status != SYSCALL_STATUS_OK || drop_count(1u) != 1u ||
			drop_count(2u) != 1u)
		return false;
	if (display_exchange_standard_streams(5u, 6u, 6u, &previous_input, &previous_output, &previous_error) !=
			SYSCALL_STATUS_OK)
		return false;
	if (previous_input != 3u || previous_output != 4u || previous_error != 4u || drop_count(3u) != 0u ||
			drop_count(4u) != 0u)
		return false;
	return true;
}

static bool setters_drop_replaced_grants_once(void) {
	if (filesystem_set_working_directory(10u) != SYSCALL_STATUS_OK || filesystem_get_working_directory() != 10u)
		return false;
	if (filesystem_set_working_directory(11u) != SYSCALL_STATUS_OK || filesystem_get_working_directory() != 11u ||
			drop_count(10u) != 1u)
		return false;
	if (filesystem_set_working_directory(11u) != SYSCALL_STATUS_OK || drop_count(11u) != 0u) return false;
	return true;
}

static bool registry_replacement_invalidates_pid_cache(void) {
	const struct registry_protocol_query query = {0};
	uint64_t subscription;
	uint64_t counter;

	if (registry_set_capability(100u) != SYSCALL_STATUS_OK) return false;
	if (registry_watch(&query, 50u, &subscription, &counter).status != REGISTRY_STATUS_OK ||
			last_delegate_target != 1000u || registry_info_calls != 1u)
		return false;
	if (registry_watch(&query, 50u, &subscription, &counter).status != REGISTRY_STATUS_OK || registry_info_calls != 1u)
		return false;
	if (registry_set_capability(200u) != SYSCALL_STATUS_OK || registry_get_capability() != 200u ||
			drop_count(100u) != 1u)
		return false;
	if (registry_watch(&query, 50u, &subscription, &counter).status != REGISTRY_STATUS_OK ||
			last_delegate_target != 2000u || registry_info_calls != 2u)
		return false;
	return true;
}

struct registry_thread_result {
	syscall_status_t set_status;
	enum registry_status watch_status;
};

static void* watch_registry(void* argument) {
	struct registry_thread_result* result = argument;
	const struct registry_protocol_query query = {0};
	uint64_t subscription;
	uint64_t counter;

	result->watch_status = registry_watch(&query, 50u, &subscription, &counter).status;
	return NULL;
}

static void* replace_registry(void* argument) {
	struct registry_thread_result* result = argument;

	result->set_status = registry_set_capability(300u);
	return NULL;
}

static bool registry_replacement_waits_for_complete_operation(void) {
	struct registry_thread_result result = {
		.set_status = SYSCALL_STATUS_FAILED,
		.watch_status = REGISTRY_STATUS_TRANSPORT_ERROR,
	};
	pthread_t caller;
	pthread_t replacer;

	pthread_mutex_lock(&test_lock);
	block_registry_call = true;
	pthread_mutex_unlock(&test_lock);
	if (pthread_create(&caller, NULL, watch_registry, &result) != 0) return false;
	pthread_mutex_lock(&test_lock);
	while (!registry_call_entered) pthread_cond_wait(&test_condition, &test_lock);
	pthread_mutex_unlock(&test_lock);
	if (pthread_create(&replacer, NULL, replace_registry, &result) != 0) return false;
	while (!registry_test_replacing_capability()) __asm__ volatile("" ::: "memory");
	if (drop_count(200u) != 0u) return false;
	pthread_mutex_lock(&test_lock);
	release_registry_call = true;
	pthread_cond_broadcast(&test_condition);
	pthread_mutex_unlock(&test_lock);
	if (pthread_join(caller, NULL) != 0 || pthread_join(replacer, NULL) != 0) return false;
	return result.watch_status == REGISTRY_STATUS_OK && result.set_status == SYSCALL_STATUS_OK &&
	       registry_get_capability() == 300u && drop_count(200u) == 1u;
}

int main(void) {
	if (!standard_stream_replacement_waits_for_users()) return 1;
	if (!setters_drop_replaced_grants_once()) return 2;
	if (!registry_replacement_invalidates_pid_cache()) return 3;
	if (!registry_replacement_waits_for_complete_operation()) return 4;
	return 0;
}
