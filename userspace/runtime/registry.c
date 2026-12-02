#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <base/cap.h>

#include <system/capability.h>
#include <runtime/registry.h>

static cap_id_t registry_cap = CAP_ID_INVALID;
static cap_id_t cached_registry_cap = CAP_ID_INVALID;
static process_id_t cached_registry_pid = PROCESS_PID_INVALID;
static size_t registry_users;
static bool registry_locked;
static bool registry_replacing;

static void registry_lock(void) {
	while (__atomic_test_and_set(&registry_locked, __ATOMIC_ACQUIRE)) __asm__ volatile("" ::: "memory");
}

static void registry_unlock(void) {
	__atomic_clear(&registry_locked, __ATOMIC_RELEASE);
}

static void registry_wait_for_replacement(void) {
	for (;;) {
		registry_lock();
		if (!registry_replacing) return;
		registry_unlock();
		__asm__ volatile("" ::: "memory");
	}
}

static cap_id_t registry_use_begin(void) {
	cap_id_t capability;

	registry_wait_for_replacement();
	capability = registry_cap;
	if (capability != CAP_ID_INVALID && registry_users == SIZE_MAX) capability = CAP_ID_INVALID;
	else if (capability != CAP_ID_INVALID) registry_users++;
	registry_unlock();
	return capability;
}

static void registry_use_end(void) {
	registry_lock();
	registry_users--;
	registry_unlock();
}

syscall_status_t registry_set_capability(cap_id_t capability) {
	cap_id_t previous;

	registry_wait_for_replacement();
	if (registry_cap == capability) {
		registry_unlock();
		return SYSCALL_STATUS_OK;
	}
	registry_replacing = true;
	registry_unlock();
	for (;;) {
		registry_lock();
		if (registry_users == 0u) break;
		registry_unlock();
		__asm__ volatile("" ::: "memory");
	}
	previous = registry_cap;
	registry_cap = capability;
	cached_registry_cap = CAP_ID_INVALID;
	cached_registry_pid = PROCESS_PID_INVALID;
	registry_replacing = false;
	registry_unlock();
	if (previous == CAP_ID_INVALID) return SYSCALL_STATUS_OK;
	return cap_drop(previous);
}

cap_id_t registry_get_capability(void) {
	cap_id_t capability;

	registry_wait_for_replacement();
	capability = registry_cap;
	registry_unlock();
	return capability;
}

#ifdef RUNTIME_CAPABILITY_STATE_TEST
bool registry_test_replacing_capability(void) {
	bool replacing;

	registry_lock();
	replacing = registry_replacing;
	registry_unlock();
	return replacing;
}
#endif

static syscall_status_t registry_call(cap_id_t capability, const void* request, size_t request_size, void* response,
		size_t response_size, size_t* out_actual_size) {
	syscall_status_t status;

	if (capability == CAP_ID_INVALID) return SYSCALL_STATUS_UNAVAILABLE;
	status = cap_call(capability, request, request_size, response, response_size, out_actual_size);
	registry_use_end();
	return status;
}

static struct registry_call_result local_error(enum registry_status status, syscall_status_t transport) {
	return (struct registry_call_result){.status = status, .transport_status = transport};
}

static struct registry_call_result call_fixed_cap(
		cap_id_t capability, const void* request, size_t request_size, void* response, size_t response_size) {
	size_t actual_size = 0u;
	syscall_status_t status;

	if (capability == CAP_ID_INVALID) return local_error(REGISTRY_STATUS_TRANSPORT_ERROR, SYSCALL_STATUS_UNAVAILABLE);
	status = cap_call(capability, request, request_size, response, response_size, &actual_size);
	if (status != SYSCALL_STATUS_OK) return local_error(REGISTRY_STATUS_TRANSPORT_ERROR, status);
	if (actual_size != response_size) return local_error(REGISTRY_STATUS_TRANSPORT_ERROR, SYSCALL_STATUS_FAILED);
	return local_error(REGISTRY_STATUS_OK, SYSCALL_STATUS_OK);
}

static struct registry_call_result call_fixed(
		const void* request, size_t request_size, void* response, size_t response_size) {
	cap_id_t capability = registry_use_begin();
	struct registry_call_result result = call_fixed_cap(capability, request, request_size, response, response_size);

	if (capability != CAP_ID_INVALID) registry_use_end();
	return result;
}

static struct registry_call_result registry_get_pid(process_id_t* out_pid, cap_id_t* out_registry_cap) {
	const struct registry_get_info_request request = {.header = {.op = REGISTRY_OP_GET_INFO}};
	struct registry_get_info_response response;
	struct registry_call_result result;
	cap_id_t capability;
	size_t actual_size = 0u;
	syscall_status_t status;

	if (out_pid == NULL || out_registry_cap == NULL)
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	*out_registry_cap = CAP_ID_INVALID;
	capability = registry_use_begin();
	if (capability == CAP_ID_INVALID) return local_error(REGISTRY_STATUS_TRANSPORT_ERROR, SYSCALL_STATUS_UNAVAILABLE);
	registry_lock();
	if (cached_registry_cap == capability && cached_registry_pid != PROCESS_PID_INVALID) {
		*out_pid = cached_registry_pid;
		registry_unlock();
		*out_registry_cap = capability;
		return local_error(REGISTRY_STATUS_OK, SYSCALL_STATUS_OK);
	}
	registry_unlock();
	status = cap_call(capability, &request, sizeof(request), &response, sizeof(response), &actual_size);
	if (status != SYSCALL_STATUS_OK || actual_size != sizeof(response)) {
		registry_use_end();
		return local_error(
				REGISTRY_STATUS_TRANSPORT_ERROR, status == SYSCALL_STATUS_OK ? SYSCALL_STATUS_FAILED : status);
	}
	if (response.status != REGISTRY_STATUS_OK || response.registry_pid == PROCESS_PID_INVALID)
		result = local_error(response.status == REGISTRY_STATUS_OK ? REGISTRY_STATUS_TRANSPORT_ERROR : response.status,
				SYSCALL_STATUS_OK);
	else result = local_error(REGISTRY_STATUS_OK, SYSCALL_STATUS_OK);
	registry_lock();
	if (result.status == REGISTRY_STATUS_OK) {
		cached_registry_cap = capability;
		cached_registry_pid = response.registry_pid;
	}
	registry_unlock();
	if (result.status != REGISTRY_STATUS_OK) {
		registry_use_end();
		return result;
	}
	*out_pid = response.registry_pid;
	*out_registry_cap = capability;
	return local_error(REGISTRY_STATUS_OK, SYSCALL_STATUS_OK);
}

struct registry_call_result registry_advertise_with_rights(const struct registry_service_selector* selector,
		uint32_t minor, cap_id_t service_capability, cap_rights_t registry_rights, cap_rights_t client_rights) {
	struct registry_advertise_request request = {.header = {.op = REGISTRY_OP_ADVERTISE}};
	struct registry_response response;
	struct registry_call_result result;
	process_id_t registry_pid;
	cap_id_t held_registry_cap = CAP_ID_INVALID;
	cap_id_t delegated = CAP_ID_INVALID;
	syscall_status_t status;

	if (selector == NULL || service_capability == CAP_ID_INVALID || client_rights == 0u ||
			(registry_rights & (client_rights | CAP_DELEGATE)) != (client_rights | CAP_DELEGATE))
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	result = registry_get_pid(&registry_pid, &held_registry_cap);
	if (result.status != REGISTRY_STATUS_OK) return result;
	status = cap_delegate(service_capability, registry_pid, registry_rights, &delegated);
	if (status != SYSCALL_STATUS_OK) {
		registry_use_end();
		return local_error(REGISTRY_STATUS_RESOURCE_FAILURE, status);
	}
	request.selector = *selector;
	request.minor = minor;
	request.capability = delegated;
	request.client_rights = client_rights;
	result = call_fixed_cap(held_registry_cap, &request, sizeof(request), &response, sizeof(response));
	registry_use_end();
	if (result.status == REGISTRY_STATUS_OK) result.status = response.status;
	if (result.status != REGISTRY_STATUS_OK) (void)cap_revoke(delegated, 0u);
	return result;
}

struct registry_call_result registry_advertise(const struct registry_service_selector* selector, uint32_t minor,
		cap_id_t service_capability, cap_rights_t client_rights) {
	return registry_advertise_with_rights(
			selector, minor, service_capability, client_rights | CAP_DELEGATE, client_rights);
}

struct registry_call_result registry_withdraw(const struct registry_service_selector* selector) {
	struct registry_withdraw_request request = {.header = {.op = REGISTRY_OP_WITHDRAW}};
	struct registry_response response;
	struct registry_call_result result;

	if (selector == NULL) return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	request.selector = *selector;
	result = call_fixed(&request, sizeof(request), &response, sizeof(response));
	if (result.status == REGISTRY_STATUS_OK) result.status = response.status;
	return result;
}

struct registry_call_result registry_acquire(
		const struct registry_protocol_query* query, const char* service, struct registry_service_handle* out_handle) {
	struct registry_acquire_request request = {.header = {.op = REGISTRY_OP_ACQUIRE}};
	struct registry_acquire_response response;
	struct registry_call_result result;

	if (query == NULL || service == NULL || out_handle == NULL)
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	if (strlcpy(request.service, service, sizeof(request.service)) >= sizeof(request.service))
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	request.query = *query;
	result = call_fixed(&request, sizeof(request), &response, sizeof(response));
	if (result.status != REGISTRY_STATUS_OK) return result;
	result.status = response.status;
	if (response.status == REGISTRY_STATUS_OK) *out_handle = response.handle;
	return result;
}

struct registry_call_result registry_grant(process_id_t target, const struct registry_protocol_query* query,
		const char* service, cap_rights_t rights, cap_id_t* out_capability) {
	struct registry_grant_request request = {.header = {.op = REGISTRY_OP_GRANT}};
	struct registry_grant_response response;
	struct registry_call_result result;

	if (target == PROCESS_PID_INVALID || query == NULL || service == NULL || rights == 0u || out_capability == NULL)
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	*out_capability = CAP_ID_INVALID;
	if (strlcpy(request.service, service, sizeof(request.service)) >= sizeof(request.service))
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	request.query = *query;
	request.target = target;
	request.rights = rights;
	result = call_fixed(&request, sizeof(request), &response, sizeof(response));
	if (result.status != REGISTRY_STATUS_OK) return result;
	result.status = response.status;
	if (response.status == REGISTRY_STATUS_OK) *out_capability = response.capability;
	return result;
}

struct registry_call_result registry_enumerate(const struct registry_protocol_query* query, uint64_t offset,
		uint64_t size, struct registry_service_info* entries, uint64_t* out_returned, uint64_t* out_total) {
	struct registry_enumerate_request request = {.header = {.op = REGISTRY_OP_ENUMERATE}};
	struct registry_enumerate_response* response;
	struct registry_call_result result;
	size_t capacity;
	size_t actual_size = 0u;
	syscall_status_t status;

	if (query == NULL || out_returned == NULL || out_total == NULL || (size != 0u && entries == NULL) ||
			size > (CAP_MAX_RESPONSE_SIZE - sizeof(*response)) / sizeof(*entries))
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	capacity = sizeof(*response) + (size_t)size * sizeof(*entries);
	response = malloc(capacity);
	if (response == NULL) return local_error(REGISTRY_STATUS_NO_MEMORY, SYSCALL_STATUS_FAILED);
	request.query = *query;
	request.offset = offset;
	request.size = size;
	cap_id_t capability = registry_use_begin();
	status = registry_call(capability, &request, sizeof(request), response, capacity, &actual_size);
	if (status != SYSCALL_STATUS_OK || actual_size < sizeof(*response) || response->returned > size ||
			actual_size != sizeof(*response) + response->returned * sizeof(*entries)) {
		free(response);
		return local_error(
				REGISTRY_STATUS_TRANSPORT_ERROR, status == SYSCALL_STATUS_OK ? SYSCALL_STATUS_FAILED : status);
	}
	result = local_error(response->status, SYSCALL_STATUS_OK);
	if (response->status == REGISTRY_STATUS_OK) {
		if (response->returned != 0u) memcpy(entries, response->entries, response->returned * sizeof(*entries));
		*out_returned = response->returned;
		*out_total = response->total;
	}
	free(response);
	return result;
}

struct registry_call_result registry_browse(const char* namespace_path, uint64_t offset, uint64_t size,
		struct registry_browse_entry* entries, uint64_t* out_returned, uint64_t* out_total) {
	struct registry_browse_request request = {.header = {.op = REGISTRY_OP_BROWSE}};
	struct registry_browse_response* response;
	struct registry_call_result result;
	size_t capacity;
	size_t actual_size = 0u;
	syscall_status_t status;

	if (namespace_path == NULL || out_returned == NULL || out_total == NULL || (size != 0u && entries == NULL) ||
			size > (CAP_MAX_RESPONSE_SIZE - sizeof(*response)) / sizeof(*entries) ||
			strlcpy(request.namespace_path, namespace_path, sizeof(request.namespace_path)) >=
					sizeof(request.namespace_path))
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	capacity = sizeof(*response) + (size_t)size * sizeof(*entries);
	response = malloc(capacity);
	if (response == NULL) return local_error(REGISTRY_STATUS_NO_MEMORY, SYSCALL_STATUS_FAILED);
	request.offset = offset;
	request.size = size;
	cap_id_t capability = registry_use_begin();
	status = registry_call(capability, &request, sizeof(request), response, capacity, &actual_size);
	if (status != SYSCALL_STATUS_OK || actual_size < sizeof(*response) || response->returned > size ||
			actual_size != sizeof(*response) + response->returned * sizeof(*entries)) {
		free(response);
		return local_error(
				REGISTRY_STATUS_TRANSPORT_ERROR, status == SYSCALL_STATUS_OK ? SYSCALL_STATUS_FAILED : status);
	}
	result = local_error(response->status, SYSCALL_STATUS_OK);
	if (response->status == REGISTRY_STATUS_OK) {
		if (response->returned != 0u) memcpy(entries, response->entries, response->returned * sizeof(*entries));
		*out_returned = response->returned;
		*out_total = response->total;
	}
	free(response);
	return result;
}

struct registry_call_result registry_watch(const struct registry_protocol_query* query, cap_id_t signal_capability,
		uint64_t* out_subscription_id, uint64_t* out_counter) {
	struct registry_watch_request request = {.header = {.op = REGISTRY_OP_WATCH}};
	struct registry_watch_response response;
	struct registry_call_result result;
	process_id_t registry_pid;
	cap_id_t held_registry_cap = CAP_ID_INVALID;
	cap_id_t delegated = CAP_ID_INVALID;
	syscall_status_t status;

	if (query == NULL || signal_capability == CAP_ID_INVALID || out_subscription_id == NULL || out_counter == NULL)
		return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	result = registry_get_pid(&registry_pid, &held_registry_cap);
	if (result.status != REGISTRY_STATUS_OK) return result;
	status = cap_delegate(signal_capability, registry_pid, CAP_SIGNAL, &delegated);
	if (status != SYSCALL_STATUS_OK) {
		registry_use_end();
		return local_error(REGISTRY_STATUS_RESOURCE_FAILURE, status);
	}
	request.query = *query;
	request.signal_capability = delegated;
	result = call_fixed_cap(held_registry_cap, &request, sizeof(request), &response, sizeof(response));
	registry_use_end();
	if (result.status == REGISTRY_STATUS_OK) result.status = response.status;
	if (result.status != REGISTRY_STATUS_OK) {
		(void)cap_revoke(delegated, 0u);
		return result;
	}
	*out_subscription_id = response.subscription_id;
	*out_counter = response.counter;
	return result;
}

struct registry_call_result registry_unwatch(uint64_t subscription_id) {
	struct registry_unwatch_request request = {
		.header = {.op = REGISTRY_OP_UNWATCH},
		.subscription_id = subscription_id,
	};
	struct registry_response response;
	struct registry_call_result result;

	if (subscription_id == 0u) return local_error(REGISTRY_STATUS_INVALID_ARGUMENT, SYSCALL_STATUS_BAD_ARGUMENT);
	result = call_fixed(&request, sizeof(request), &response, sizeof(response));
	if (result.status == REGISTRY_STATUS_OK) result.status = response.status;
	return result;
}
