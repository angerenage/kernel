#include "boot_module.h"

#include <libc/stdlib.h>
#include <libc/string.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/cap.h>
#include <base/math.h>
#include <base/module.h>
#include <base/syscall.h>
#include <boot/info.h>
#include <core/address_space.h>
#include <core/capability.h>
#include <core/memory.h>
#include <core/mm.h>
#include <core/process.h>
#include <core/spinlock.h>
#include <kernel/capability.h>

#include "memory.h"

static cap_object_id_t* boot_module_object_ids;
static struct memory** boot_module_memories;
static size_t boot_module_object_count;
static cap_object_id_t boot_module_provider_object_id = CAP_OBJECT_ID_INVALID;
static struct spinlock boot_module_state_lock =
		SPINLOCK_INIT_CLASS("boot_module_state", SPINLOCK_ORDER_VADDR, SPINLOCK_FLAG_IRQSAVE);

struct boot_module_mapping_layout {
	size_t data_offset;
	size_t mapping_size;
};

static bool boot_module_mapping_layout(
		const struct boot_module* module, struct boot_module_mapping_layout* out_layout) {
	uintptr_t module_address;
	size_t mapped_size;
	size_t granule = address_space_minimum_mapping_size(address_space_kernel());

	if (module == NULL || out_layout == NULL || granule == 0u) return false;
	module_address = (uintptr_t)module->address;
	if (module_address < mm_info.direct_map_offset || module->size == 0u) return false;
	out_layout->data_offset = (size_t)((module_address - mm_info.direct_map_offset) & (uintptr_t)(granule - 1u));
	if (add_overflow_size(out_layout->data_offset, module->size, &mapped_size) ||
			!align_up_size(mapped_size, granule, &mapped_size)) {
		return false;
	}
	out_layout->mapping_size = mapped_size;
	return mapped_size != 0u;
}

static bool boot_module_state_init(void) {
	cap_object_id_t* ids;
	struct memory** memories;
	size_t count = boot_module_count();
	struct irq_state state;
	bool initialized;

	if (count == 0u) return true;
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	initialized = boot_module_object_ids != NULL && boot_module_memories != NULL && boot_module_object_count == count;
	if (boot_module_object_ids != NULL || boot_module_memories != NULL) {
		spinlock_unlock_irqrestore(&boot_module_state_lock, state);
		return initialized;
	}
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	ids = calloc(count, sizeof(*ids));
	memories = calloc(count, sizeof(*memories));
	if (ids == NULL || memories == NULL) {
		free(ids);
		free(memories);
		return false;
	}
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	if (boot_module_object_ids == NULL) {
		boot_module_object_ids = ids;
		boot_module_memories = memories;
		boot_module_object_count = count;
		ids = NULL;
		memories = NULL;
	}
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	free(ids);
	free(memories);
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	initialized = boot_module_object_count == count;
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	return initialized;
}

static bool boot_module_object_id_get(size_t module_index, cap_object_id_t* out_object_id) {
	struct irq_state state;

	if (out_object_id == NULL) return false;
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	if (module_index >= boot_module_object_count || boot_module_object_ids == NULL) {
		spinlock_unlock_irqrestore(&boot_module_state_lock, state);
		return false;
	}
	*out_object_id = boot_module_object_ids[module_index];
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	return true;
}

static bool boot_module_object_id_publish(
		size_t module_index, cap_object_id_t candidate, cap_object_id_t* out_object_id) {
	struct irq_state state;

	if (candidate == CAP_OBJECT_ID_INVALID || out_object_id == NULL) return false;
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	if (module_index >= boot_module_object_count || boot_module_object_ids == NULL) {
		spinlock_unlock_irqrestore(&boot_module_state_lock, state);
		return false;
	}
	if (boot_module_object_ids[module_index] == CAP_OBJECT_ID_INVALID) boot_module_object_ids[module_index] = candidate;
	*out_object_id = boot_module_object_ids[module_index];
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	return true;
}

static struct memory* boot_module_memory_acquire(
		size_t module_index, const struct boot_module* module, const struct boot_module_mapping_layout* layout) {
	struct memory* candidate = NULL;
	struct memory* memory = NULL;
	struct irq_state state;

	state = spinlock_lock_irqsave(&boot_module_state_lock);
	if (module_index < boot_module_object_count && boot_module_memories != NULL &&
			boot_module_memories[module_index] != NULL && memory_retain(boot_module_memories[module_index]))
		memory = boot_module_memories[module_index];
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	if (memory != NULL) return memory;

	if (!memory_create_anonymous(layout->mapping_size, &candidate) ||
			!memory_write(candidate, layout->data_offset, module->address, module->size)) {
		memory_release(candidate);
		return NULL;
	}
	state = spinlock_lock_irqsave(&boot_module_state_lock);
	if (module_index < boot_module_object_count && boot_module_memories != NULL) {
		if (boot_module_memories[module_index] == NULL) {
			boot_module_memories[module_index] = candidate;
			candidate = NULL;
		}
		if (memory_retain(boot_module_memories[module_index])) memory = boot_module_memories[module_index];
	}
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	memory_release(candidate);
	return memory;
}

static syscall_result_t boot_module_info_handler(
		const struct cap_request* req, module_id_t id, const struct boot_module* module) {
	struct module_info_response response = {
		.id = id,
		.size = module->size,
		.media_type = module->media_type,
	};

	if (req->request_size < sizeof(struct module_info_request) || !cap_kernel_response_fits(req, sizeof(response))) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}

	strlcpy(response.name, module->name != NULL ? module->name : "", sizeof(response.name));
	strlcpy(response.path, module->path != NULL ? module->path : "", sizeof(response.path));
	return cap_kernel_write_response(req, &response, sizeof(response));
}

static syscall_result_t boot_module_map_handler(
		const struct cap_request* req, size_t module_index, const struct boot_module* module) {
	struct boot_module_mapping_layout layout;
	struct module_map_response response = {0};
	struct process* caller;
	struct address_space* space;
	struct mapping* mapping = NULL;
	struct memory* memory = NULL;
	syscall_result_t result;

	if (req->request_size < sizeof(struct module_map_request) || !cap_kernel_response_fits(req, sizeof(response))) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	caller = process_acquire(req->caller);
	if (caller == NULL) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	space = process_address_space(caller);
	if (space == NULL || !boot_module_mapping_layout(module, &layout)) {
		process_release(caller);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	memory = boot_module_memory_acquire(module_index, module, &layout);
	if (memory == NULL || !address_space_map(space,
								  &(const struct address_space_mapping_request){
									  .memory = memory,
									  .access = MEMORY_ACCESS_READ,
								  },
								  &mapping)) {
		memory_release(memory);
		process_release(caller);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	memory_release(memory);
	response.mapping_cap = kernel_mapping_publish(caller,
			req->caller,
			mapping,
			CAP_CALL | CAP_READ | CAP_MAP | CAP_DESTROY | CAP_DELEGATE,
			MEMORY_ACCESS_READ);
	response.address = mapping_address(mapping);
	response.mapping_size = mapping_size(mapping);
	response.data_offset = layout.data_offset;
	if (response.mapping_cap == CAP_ID_INVALID) {
		(void)address_space_unmap(space, mapping);
		mapping_release(mapping);
		process_release(caller);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	mapping_release(mapping);
	result = cap_kernel_write_response(req, &response, sizeof(response));
	if (result.status != SYSCALL_STATUS_OK) {
		(void)kernel_mapping_discard_unpublished(response.mapping_cap, req->caller);
	}
	process_release(caller);
	return result;
}

static syscall_result_t boot_module_read_handler(const struct cap_request* req, const struct boot_module* module) {
	struct module_read_request request;

	if (req->request_size < sizeof(request)) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	memcpy(&request, req->request, sizeof(request));
	if (request.size == 0u && request.offset <= module->size) return syscall_result_ok(0u);
	if (request.size > CAP_MAX_RESPONSE_SIZE || request.offset > module->size ||
			request.size > module->size - request.offset || !cap_kernel_response_fits(req, request.size)) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	return cap_kernel_write_response(req, (const uint8_t*)module->address + (size_t)request.offset, request.size);
}

static syscall_result_t boot_module_resolve_handler(const struct cap_request* req) {
	struct module_provider_resolve_request request;
	const char* name;
	size_t expected_size;
	size_t count;

	if ((req->rights & CAP_READ) != CAP_READ || req->request == NULL || req->request_size < sizeof(request) ||
			!cap_kernel_response_fits(req, sizeof(struct module_provider_resolve_response))) {
		return syscall_result_error(
				(req->rights & CAP_READ) != CAP_READ ? SYSCALL_STATUS_DENIED : SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	memcpy(&request, req->request, sizeof(request));
	if (request.header.op != MODULE_PROVIDER_OP_RESOLVE || request.name_size == 0u ||
			add_overflow_size(sizeof(request), request.name_size, &expected_size) ||
			expected_size != req->request_size) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	name = (const char*)req->request + sizeof(request);
	if (name[request.name_size - 1u] != '\0') return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);

	count = boot_module_count();
	for (size_t i = 0u; i < count; i++) {
		const struct boot_module* module = boot_module_get(i);
		struct module_provider_resolve_response response;
		syscall_result_t result;

		if (module == NULL || !((module->name != NULL && strcmp(module->name, name) == 0) ||
									  (module->path != NULL && strcmp(module->path, name) == 0))) {
			continue;
		}
		response = (struct module_provider_resolve_response){
			.id = (module_id_t)i + 1u,
			.cap = kernel_capability_boot_module_grant(i, req->caller),
			.size = module->size,
			.media_type = module->media_type,
		};
		if (response.cap == CAP_ID_INVALID) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
		strlcpy(response.name, module->name != NULL ? module->name : "", sizeof(response.name));
		strlcpy(response.path, module->path != NULL ? module->path : "", sizeof(response.path));
		result = cap_kernel_write_response(req, &response, sizeof(response));
		if (result.status != SYSCALL_STATUS_OK) (void)cap_destroy_by_id(response.cap);
		return result;
	}
	return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
}

static syscall_result_t boot_module_enumerate_handler(const struct cap_request* req) {
	struct module_provider_enumerate_request request;
	struct module_provider_enumerate_response* response;
	size_t maximum_count;
	size_t offset;
	size_t returned;
	size_t response_size;
	size_t total;
	syscall_result_t result;

	if ((req->rights & CAP_READ) != CAP_READ) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
	if (req->request == NULL || req->request_size != sizeof(request) || req->response_capacity < sizeof(*response))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	memcpy(&request, req->request, sizeof(request));
	maximum_count = (CAP_MAX_RESPONSE_SIZE - sizeof(*response)) / sizeof(struct module_provider_entry);
	if (request.header.op != MODULE_PROVIDER_OP_ENUMERATE || request.reserved != 0u || request.count > maximum_count ||
			request.count > (req->response_capacity - sizeof(*response)) / sizeof(struct module_provider_entry))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);

	total = boot_module_count();
	offset = request.offset > total ? total : (size_t)request.offset;
	returned = total - offset;
	if (returned > (size_t)request.count) returned = (size_t)request.count;
	response_size = sizeof(*response) + returned * sizeof(struct module_provider_entry);
	response = calloc(1u, response_size);
	if (response == NULL) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	response->total = total;
	response->returned = returned;
	for (size_t i = 0u; i < returned; i++) {
		const struct boot_module* module = boot_module_get(offset + i);
		if (module == NULL) {
			free(response);
			return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
		}
		response->entries[i].id = (module_id_t)(offset + i) + 1u;
		response->entries[i].size = module->size;
		response->entries[i].media_type = module->media_type;
		strlcpy(response->entries[i].name, module->name != NULL ? module->name : "", sizeof(response->entries[i].name));
		strlcpy(response->entries[i].path, module->path != NULL ? module->path : "", sizeof(response->entries[i].path));
	}
	result = cap_kernel_write_response(req, response, response_size);
	free(response);
	return result;
}

static syscall_result_t boot_module_provider_handler(const struct cap_request* req) {
	uint32_t operation;

	if (req->request == NULL || req->request_size < sizeof(operation)) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	memcpy(&operation, req->request, sizeof(operation));
	switch (operation) {
	case MODULE_PROVIDER_OP_RESOLVE:
		return boot_module_resolve_handler(req);
	case MODULE_PROVIDER_OP_ENUMERATE:
		return boot_module_enumerate_handler(req);
	default:
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
}

static syscall_result_t boot_module_handler(const struct cap_request* req) {
	uint32_t operation;
	module_id_t id = (module_id_t)req->object_id;

	if (id == MODULE_ID_INVALID || req->request_size < sizeof(operation)) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	memcpy(&operation, req->request, sizeof(operation));
	const struct boot_module* module = boot_module_get((size_t)(id - 1u));
	if (module == NULL) return syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u);

	switch (operation) {
	case MODULE_OP_INFO:
		if ((req->rights & CAP_READ) != CAP_READ) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		return boot_module_info_handler(req, id, module);
	case MODULE_OP_MAP:
		if ((req->rights & CAP_MAP) != CAP_MAP) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		return boot_module_map_handler(req, (size_t)(id - 1u), module);
	case MODULE_OP_READ:
		if ((req->rights & CAP_READ) != CAP_READ) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		return boot_module_read_handler(req, module);
	default:
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
}

syscall_result_t kernel_capability_boot_module_get(
		cap_id_t module_cap, process_id_t caller, cap_rights_t required_rights, const struct boot_module** out_module) {
	struct cap_object* object;
	enum cap_result result;
	module_id_t id;

	if (module_cap == CAP_ID_INVALID || caller == PROCESS_PID_INVALID || out_module == NULL) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	*out_module = NULL;
	result = cap_object_acquire_for_use(caller, module_cap, required_rights, &object, NULL);
	if (result != CAP_OK)
		return syscall_result_error(result == CAP_NOT_AUTHORIZED || result == CAP_RIGHTS_EXCEEDED
											? SYSCALL_STATUS_DENIED
											: SYSCALL_STATUS_BAD_ARGUMENT,
				0u);
	if (object == NULL || object->handler != boot_module_handler) {
		cap_object_release(object);
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}

	id = (module_id_t)object->object_id;
	if (id != MODULE_ID_INVALID) *out_module = boot_module_get((size_t)(id - 1u));
	cap_object_release(object);
	return *out_module == NULL ? syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u) : syscall_result_ok(0u);
}

bool kernel_capability_boot_module_provider_init(void) {
	if (!boot_module_state_init()) return false;
	boot_module_provider_object_id = cap_object_create_kernel(0u, boot_module_provider_handler, NULL);
	return boot_module_provider_object_id != CAP_OBJECT_ID_INVALID;
}

bool kernel_capability_boot_module_provider_available(void) {
	struct irq_state state;
	size_t count = boot_module_count();
	bool available;

	state = spinlock_lock_irqsave(&boot_module_state_lock);
	available = boot_module_provider_object_id != CAP_OBJECT_ID_INVALID && count != 0u &&
	            boot_module_object_ids != NULL && boot_module_memories != NULL && boot_module_object_count == count;
	spinlock_unlock_irqrestore(&boot_module_state_lock, state);
	return available;
}

cap_id_t kernel_capability_boot_module_provider_grant(process_id_t recipient) {
	if (!kernel_capability_boot_module_provider_available()) return CAP_ID_INVALID;
	return cap_create(boot_module_provider_object_id, recipient, CAP_CALL | CAP_READ | CAP_DELEGATE, NULL);
}

cap_id_t kernel_capability_boot_module_grant(size_t module_index, process_id_t recipient) {
	cap_object_id_t object_id;
	cap_object_id_t candidate;

	if (!boot_module_state_init()) return CAP_ID_INVALID;
	if (!boot_module_object_id_get(module_index, &object_id)) return CAP_ID_INVALID;
	if (object_id == CAP_OBJECT_ID_INVALID) {
		const uint64_t raw_id = (uint64_t)module_index + 1u;
		if (boot_module_get(module_index) == NULL) return CAP_ID_INVALID;

		candidate = cap_object_create_kernel(raw_id, boot_module_handler, NULL);
		if (!boot_module_object_id_publish(module_index, candidate, &object_id)) return CAP_ID_INVALID;
	}
	return cap_create(object_id, recipient, CAP_READ | CAP_MAP | CAP_CALL, NULL);
}
