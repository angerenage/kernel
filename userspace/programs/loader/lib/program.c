#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <base/startup.h>

#include <protocol/loader.h>
#include <system/capability.h>
#include <system/process.h>
#include <runtime/program.h>
#include <runtime/registry.h>

#define LOADER_PROTOCOL_VERSION_MAJOR 1u
#define LOADER_PROTOCOL_VERSION_MINOR 0u

struct cached_loader {
	char service[REGISTRY_NAME_MAX + 1u];
	process_id_t owner;
	cap_id_t capability;
};

static struct cached_loader loader_cache = {
	.owner = PROCESS_PID_INVALID,
	.capability = CAP_ID_INVALID,
};
static bool loader_cache_locked;

static void loader_cache_lock(void) {
	while (__atomic_test_and_set(&loader_cache_locked, __ATOMIC_ACQUIRE)) __asm__ volatile("" ::: "memory");
}

static void loader_cache_unlock(void) {
	__atomic_clear(&loader_cache_locked, __ATOMIC_RELEASE);
}

static syscall_status_t registry_result_status(struct registry_call_result result) {
	if (result.transport_status != SYSCALL_STATUS_OK) return result.transport_status;
	switch (result.status) {
	case REGISTRY_STATUS_OK:
		return SYSCALL_STATUS_OK;
	case REGISTRY_STATUS_INVALID_ARGUMENT:
		return SYSCALL_STATUS_BAD_ARGUMENT;
	case REGISTRY_STATUS_NOT_FOUND:
		return SYSCALL_STATUS_UNAVAILABLE;
	case REGISTRY_STATUS_DENIED:
		return SYSCALL_STATUS_DENIED;
	default:
		return SYSCALL_STATUS_FAILED;
	}
}

static bool cached_loader_matches(const char* service) {
	bool valid = false;
	syscall_status_t status;

	if (loader_cache.capability == CAP_ID_INVALID || loader_cache.owner == PROCESS_PID_INVALID ||
			strcmp(loader_cache.service, service) != 0)
		return false;
	status = cap_valid(loader_cache.capability, &valid);
	return status == SYSCALL_STATUS_OK && valid;
}

static syscall_status_t resolve_loader(const char* service, struct cached_loader* out_loader) {
	static const struct registry_protocol_query query = {
		.namespace_path = PROGRAM_LOADER_NAMESPACE,
		.protocol = LOADER_PROTOCOL_NAME,
		.major = LOADER_PROTOCOL_VERSION_MAJOR,
		.minor = LOADER_PROTOCOL_VERSION_MINOR,
	};
	struct registry_service_handle handle;
	struct registry_call_result result;
	struct cached_loader replacement;
	syscall_status_t cleanup_status;

	if (service == NULL || out_loader == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	if (cached_loader_matches(service)) {
		*out_loader = loader_cache;
		return SYSCALL_STATUS_OK;
	}

	result = registry_acquire(&query, service, &handle);
	if (result.status != REGISTRY_STATUS_OK || result.transport_status != SYSCALL_STATUS_OK)
		return registry_result_status(result);
	if (handle.capability == CAP_ID_INVALID || handle.owner == PROCESS_PID_INVALID) return SYSCALL_STATUS_FAILED;

	replacement = (struct cached_loader){
		.owner = handle.owner,
		.capability = handle.capability,
	};
	(void)strlcpy(replacement.service, handle.info.selector.service, sizeof(replacement.service));

	if (loader_cache.capability != CAP_ID_INVALID && loader_cache.capability != replacement.capability) {
		cleanup_status = cap_drop(loader_cache.capability);
		if (cleanup_status != SYSCALL_STATUS_OK) {
			(void)cap_drop(replacement.capability);
			return cleanup_status;
		}
	}

	loader_cache = replacement;
	*out_loader = loader_cache;
	return SYSCALL_STATUS_OK;
}

static syscall_status_t loader_load(cap_id_t loader_cap, cap_id_t domain_cap, cap_id_t file_cap, const char* name,
		size_t name_size, struct program_load_result* out_result) {
	struct loader_v1_load_request* request;
	struct loader_v1_load_response response;
	size_t request_size;
	size_t response_size = 0u;
	syscall_status_t status;

	if (name_size > UINT32_MAX || name_size > CAP_MAX_REQUEST_SIZE - sizeof(*request))
		return SYSCALL_STATUS_BAD_ARGUMENT;
	request_size = sizeof(*request) + name_size;
	request = malloc(request_size);
	if (request == NULL) return SYSCALL_STATUS_FAILED;

	*request = (struct loader_v1_load_request){
		.header = {.op = LOADER_V1_OP_LOAD},
		.file_cap = file_cap,
		.domain_cap = domain_cap,
		.name_size = (uint32_t)name_size,
	};
	memcpy(request + 1, name, name_size);
	status = cap_call(loader_cap, request, request_size, &response, sizeof(response), &response_size);
	free(request);
	if (status != SYSCALL_STATUS_OK) return status;
	if (response_size != sizeof(response) || response.load_cap == CAP_ID_INVALID ||
			response.process_id == PROCESS_PID_INVALID)
		return SYSCALL_STATUS_FAILED;
	*out_result = (struct program_load_result){
		.load_cap = response.load_cap,
		.process_id = response.process_id,
	};
	return SYSCALL_STATUS_OK;
}

static void cancel_loaded_program(struct program_load_result* load) {
	if (load->load_cap != CAP_ID_INVALID && program_cancel(load->load_cap) == SYSCALL_STATUS_OK)
		*load = (struct program_load_result){.load_cap = CAP_ID_INVALID, .process_id = PROCESS_PID_INVALID};
}

static syscall_status_t program_load_locked(const char* service, cap_id_t domain_cap, cap_id_t file_cap,
		const char* name, size_t name_size, struct program_load_result* out_result) {
	struct cached_loader loader;
	cap_id_t delegated_file = CAP_ID_INVALID;
	cap_id_t delegated_domain = CAP_ID_INVALID;
	syscall_status_t cleanup_status;
	syscall_status_t status;
	bool valid = false;

	/* Temporary delegations must have a parent directly owned by this caller. */
	status = cap_valid(domain_cap, &valid);
	if (status != SYSCALL_STATUS_OK) return status;
	if (!valid) return SYSCALL_STATUS_DENIED;
	status = cap_valid(file_cap, &valid);
	if (status != SYSCALL_STATUS_OK) return status;
	if (!valid) return SYSCALL_STATUS_DENIED;
	status = resolve_loader(service, &loader);
	if (status != SYSCALL_STATUS_OK) return status;
	status = cap_delegate(file_cap, loader.owner, LOADER_V1_FILE_CAP_RIGHTS, &delegated_file);
	if (status != SYSCALL_STATUS_OK) return status;
	status = cap_delegate(domain_cap, loader.owner, LOADER_V1_DOMAIN_CAP_RIGHTS, &delegated_domain);
	if (status == SYSCALL_STATUS_OK)
		status = loader_load(loader.capability, delegated_domain, delegated_file, name, name_size, out_result);

	/* Revoke both, including when LOAD or the second delegation failed. */
	cleanup_status = cap_revoke(delegated_file, 0u);
	if (delegated_domain != CAP_ID_INVALID) {
		syscall_status_t domain_status = cap_revoke(delegated_domain, 0u);
		if (cleanup_status == SYSCALL_STATUS_OK) cleanup_status = domain_status;
	}
	if (cleanup_status != SYSCALL_STATUS_OK) {
		cancel_loaded_program(out_result);
		return cleanup_status;
	}
	return status;
}

syscall_status_t program_load_in_domain(const char* service, cap_id_t domain_cap, cap_id_t file_cap, const char* name,
		size_t name_size, struct program_load_result* out_result) {
	syscall_status_t status;

	if (out_result == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_result = (struct program_load_result){.load_cap = CAP_ID_INVALID, .process_id = PROCESS_PID_INVALID};
	if (service == NULL || domain_cap == CAP_ID_INVALID || file_cap == CAP_ID_INVALID || name == NULL ||
			name_size == 0u || memchr(name, '\0', name_size) != NULL)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	loader_cache_lock();
	status = program_load_locked(service, domain_cap, file_cap, name, name_size, out_result);
	loader_cache_unlock();
	return status;
}

syscall_status_t program_load(const char* service, cap_id_t file_cap, const char* name, size_t name_size,
		struct program_load_result* out_result) {
	struct self_info self = {0};
	syscall_status_t status;
	syscall_status_t cleanup_status = SYSCALL_STATUS_OK;
	if (out_result == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_result = (struct program_load_result){.load_cap = CAP_ID_INVALID, .process_id = PROCESS_PID_INVALID};
	if (service == NULL || file_cap == CAP_ID_INVALID || name == NULL || name_size == 0u ||
			memchr(name, '\0', name_size) != NULL)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	status = process_self_info(&self);
	if (status == SYSCALL_STATUS_OK) {
		if (self.domain_cap == CAP_ID_INVALID) status = SYSCALL_STATUS_FAILED;
		else status = program_load_in_domain(service, self.domain_cap, file_cap, name, name_size, out_result);
	}
	const cap_id_t caps[] = {self.domain_cap, self.main_thread_cap, self.address_space_cap, self.self_cap};
	for (size_t i = 0u; i < sizeof(caps) / sizeof(caps[0]); i++) {
		if (caps[i] == CAP_ID_INVALID) continue;
		syscall_status_t drop_status = cap_drop(caps[i]);
		if (cleanup_status == SYSCALL_STATUS_OK) cleanup_status = drop_status;
	}
	if (cleanup_status != SYSCALL_STATUS_OK) {
		cancel_loaded_program(out_result);
		return cleanup_status;
	}
	return status;
}

static syscall_status_t argv_wire_size(size_t argc, const char* const argv[], size_t* out_size) {
	size_t total = 0u;

	if (out_size == NULL || argc > UINT32_MAX || (argc != 0u && argv == NULL)) return SYSCALL_STATUS_BAD_ARGUMENT;
	for (size_t i = 0u; i < argc; i++) {
		size_t length;
		if (argv[i] == NULL) return SYSCALL_STATUS_BAD_ARGUMENT;
		length = strlen(argv[i]) + 1u;
		if (length > UINT32_MAX - total) return SYSCALL_STATUS_BAD_ARGUMENT;
		total += length;
	}
	*out_size = total;
	return SYSCALL_STATUS_OK;
}

syscall_status_t program_run(const struct program_load_result* load, size_t argc, const char* const argv[], size_t capc,
		const struct program_capability_argument capv[], struct program_run_result* out_result) {
	struct loader_v1_run_request* request;
	struct loader_v1_run_response response = {
		.process_cap = CAP_ID_INVALID,
		.thread_cap = CAP_ID_INVALID,
	};
	struct loader_v1_capability_argument* delegated;
	char* cursor;
	size_t argv_size;
	size_t capability_size;
	size_t request_size;
	size_t response_size = 0u;
	syscall_status_t status;

	if (load == NULL || load->load_cap == CAP_ID_INVALID || load->process_id == PROCESS_PID_INVALID ||
			capc < PROCESS_STARTUP_CAP_COUNT || capc > UINT32_MAX || capv == NULL || out_result == NULL)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_result = (struct program_run_result){
		.process_cap = CAP_ID_INVALID,
		.thread_cap = CAP_ID_INVALID,
	};
	status = argv_wire_size(argc, argv, &argv_size);
	if (status != SYSCALL_STATUS_OK) return status;
	if (capc > (CAP_MAX_REQUEST_SIZE - sizeof(*request)) / sizeof(*delegated)) return SYSCALL_STATUS_BAD_ARGUMENT;
	capability_size = capc * sizeof(*delegated);
	if (argv_size > CAP_MAX_REQUEST_SIZE - sizeof(*request) - capability_size) return SYSCALL_STATUS_BAD_ARGUMENT;

	request_size = sizeof(*request) + capability_size + argv_size;
	request = malloc(request_size);
	if (request == NULL) return SYSCALL_STATUS_FAILED;
	*request = (struct loader_v1_run_request){
		.header = {.op = LOADER_V1_OP_RUN},
		.argc = (uint32_t)argc,
		.argv_size = (uint32_t)argv_size,
		.capc = (uint32_t)capc,
	};
	delegated = (struct loader_v1_capability_argument*)(request + 1);
	for (size_t i = 0u; i < capc; i++) delegated[i] = (struct loader_v1_capability_argument){0};
	for (size_t i = 0u; i < capc; i++) {
		if (capv[i].capability == CAP_ID_INVALID) continue;
		if (capv[i].rights == 0u) {
			status = SYSCALL_STATUS_BAD_ARGUMENT;
			goto rollback;
		}
		status = cap_delegate(capv[i].capability, load->process_id, capv[i].rights, &delegated[i].capability);
		if (status != SYSCALL_STATUS_OK) goto rollback;
		delegated[i].rights = capv[i].rights;
	}
	cursor = (char*)(delegated + capc);
	for (size_t i = 0u; i < argc; i++) {
		size_t length = strlen(argv[i]) + 1u;
		memcpy(cursor, argv[i], length);
		cursor += length;
	}

	status = cap_call(load->load_cap, request, request_size, &response, sizeof(response), &response_size);
	if (status != SYSCALL_STATUS_OK) goto rollback;
	if (response_size != sizeof(response) || response.process_cap == CAP_ID_INVALID ||
			response.thread_cap == CAP_ID_INVALID) {
		if (response_size < offsetof(struct loader_v1_run_response, thread_cap) + sizeof(response.thread_cap))
			response.thread_cap = CAP_ID_INVALID;
		if (response_size < offsetof(struct loader_v1_run_response, process_cap) + sizeof(response.process_cap))
			response.process_cap = CAP_ID_INVALID;
		if (response.thread_cap != CAP_ID_INVALID) (void)cap_drop(response.thread_cap);
		if (response.process_cap != CAP_ID_INVALID) {
			(void)process_kill(response.process_cap, PROCESS_EXIT_SYSTEM_RUNTIME_INIT_FAILED);
			(void)process_wait(response.process_cap, NULL);
			(void)cap_drop(response.process_cap);
		}
		status = SYSCALL_STATUS_FAILED;
		goto rollback;
	}
	free(request);
	*out_result = (struct program_run_result){
		.process_cap = response.process_cap,
		.thread_cap = response.thread_cap,
	};
	return SYSCALL_STATUS_OK;

rollback:
	for (size_t i = 0u; i < capc; i++) {
		if (delegated[i].capability != CAP_ID_INVALID) (void)cap_revoke(delegated[i].capability, 0u);
	}
	free(request);
	return status;
}

syscall_status_t program_cancel(cap_id_t load_cap) {
	const struct loader_v1_cancel_request request = {
		.header = {.op = LOADER_V1_OP_CANCEL},
	};

	if (load_cap == CAP_ID_INVALID) return SYSCALL_STATUS_BAD_ARGUMENT;
	return cap_call(load_cap, &request, sizeof(request), NULL, 0u, NULL);
}
