#include "boot_resource.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <base/cap.h>
#include <base/framebuffer.h>
#include <base/kernel_resource.h>
#include <base/math.h>
#include <base/syscall.h>
#include <boot/info.h>
#include <hal/paging.h>
#include <core/address_space.h>
#include <core/capability.h>
#include <core/memory.h>
#include <core/mm.h>
#include <core/process.h>
#include <core/spinlock.h>
#include <kernel/capability.h>

#include "memory.h"

static cap_object_id_t framebuffer_object_id = CAP_OBJECT_ID_INVALID;
static struct memory* framebuffer_memory;
static struct spinlock framebuffer_memory_lock =
		SPINLOCK_INIT_CLASS("framebuffer_memory", SPINLOCK_ORDER_VADDR, SPINLOCK_FLAG_IRQSAVE);

struct external_mapping_layout {
	uintptr_t physical_base;
	size_t data_offset;
	size_t mapping_size;
};

struct external_mapping_result {
	cap_id_t mapping_cap;
	uintptr_t address;
	size_t mapping_size;
	size_t data_offset;
};

static bool physical_range_owned_by(uintptr_t base, size_t size, enum mem_range_type type) {
	const struct boot_info* info = boot_info_get();
	uintptr_t end;
	bool covered = false;

	if (info == NULL || info->memory_map == NULL || size == 0u || base > UINTPTR_MAX - size) return false;
	end = base + size;
	for (size_t i = 0u; i < info->memory_map_count; i++) {
		const struct mem_range* range = &info->memory_map[i];
		uintptr_t range_end;

		if (range->length == 0u || range->base > UINTPTR_MAX - range->length) continue;
		range_end = range->base + range->length;
		if (base >= range->base && end <= range_end && range->type == type) covered = true;
		if (base < range_end && range->base < end && range->type != type) return false;
	}
	return covered;
}

static bool external_mapping_layout(const void* address, size_t size, struct external_mapping_layout* out) {
	uintptr_t virtual_address;
	uintptr_t physical_address;
	size_t mapped_size;
	size_t granule = address_space_minimum_mapping_size(address_space_kernel());

	if (address == NULL || size == 0u || out == NULL || granule == 0u) return false;
	virtual_address = (uintptr_t)address;
	if (virtual_address < mm_info.direct_map_offset) return false;
	physical_address = virtual_address - mm_info.direct_map_offset;
	out->physical_base = physical_address & ~(uintptr_t)(granule - 1u);
	out->data_offset = (size_t)(physical_address - out->physical_base);
	if (add_overflow_size(out->data_offset, size, &mapped_size) || !align_up_size(mapped_size, granule, &mapped_size)) {
		return false;
	}
	out->mapping_size = mapped_size;
	return mapped_size != 0u && physical_range_owned_by(out->physical_base, mapped_size, MEM_RANGE_FRAMEBUFFER);
}

static syscall_result_t external_mapping_create(const struct cap_request* req, const void* address, size_t size,
		memory_access_t access, enum memory_type memory_type, struct external_mapping_result* out) {
	struct external_mapping_layout layout;
	struct process* caller;
	struct address_space* space;
	struct memory* memory = NULL;
	struct mapping* mapping = NULL;

	if (req == NULL || out == NULL || !external_mapping_layout(address, size, &layout)) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	*out = (struct external_mapping_result){.mapping_cap = CAP_ID_INVALID};
	caller = process_acquire(req->caller);
	if (caller == NULL) return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	space = process_address_space(caller);
	if (space != NULL) {
		struct irq_state state = spinlock_lock_irqsave(&framebuffer_memory_lock);
		if (framebuffer_memory == NULL)
			(void)memory_create_physical(
					&(const struct memory_physical_request){
						.physical_address = layout.physical_base,
						.size = layout.mapping_size,
						.memory_type = memory_type,
						.external_cpu_accessible = true,
					},
					&framebuffer_memory);
		if (framebuffer_memory != NULL && memory_retain(framebuffer_memory)) memory = framebuffer_memory;
		spinlock_unlock_irqrestore(&framebuffer_memory_lock, state);
	}
	if (memory == NULL || !address_space_map(space,
								  &(const struct address_space_mapping_request){.memory = memory, .access = access},
								  &mapping)) {
		memory_release(memory);
		process_release(caller);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	memory_release(memory);
	out->mapping_cap = kernel_mapping_publish(caller,
			req->caller,
			mapping,
			CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DESTROY | CAP_DELEGATE,
			access);
	out->address = mapping_address(mapping);
	out->mapping_size = mapping_size(mapping);
	out->data_offset = layout.data_offset;
	if (out->mapping_cap == CAP_ID_INVALID) {
		(void)address_space_unmap(space, mapping);
		mapping_release(mapping);
		process_release(caller);
		return syscall_result_error(SYSCALL_STATUS_FAILED, 0u);
	}
	mapping_release(mapping);
	process_release(caller);
	return syscall_result_ok(0u);
}

static bool framebuffer_get(struct boot_framebuffer* out, size_t* out_size) {
	if (out == NULL || out_size == NULL || !boot_framebuffer_get(out) || (uint64_t)(size_t)out->pitch != out->pitch ||
			(uint64_t)(size_t)out->height != out->height ||
			mul_overflow_size((size_t)out->pitch, (size_t)out->height, out_size) || *out_size == 0u) {
		return false;
	}
	return true;
}

static syscall_result_t framebuffer_info_handler(
		const struct cap_request* req, const struct boot_framebuffer* framebuffer, size_t size) {
	const struct framebuffer_info_response response = {
		.size = size,
		.width = framebuffer->width,
		.height = framebuffer->height,
		.pitch = framebuffer->pitch,
		.bpp = framebuffer->bpp,
		.memory_model = framebuffer->memory_model,
		.red_mask_size = framebuffer->red_mask_size,
		.red_mask_shift = framebuffer->red_mask_shift,
		.green_mask_size = framebuffer->green_mask_size,
		.green_mask_shift = framebuffer->green_mask_shift,
		.blue_mask_size = framebuffer->blue_mask_size,
		.blue_mask_shift = framebuffer->blue_mask_shift,
	};

	if (req->request_size < sizeof(struct framebuffer_info_request) ||
			!cap_kernel_response_fits(req, sizeof(response))) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	return cap_kernel_write_response(req, &response, sizeof(response));
}

static syscall_result_t framebuffer_map_handler(
		const struct cap_request* req, const struct boot_framebuffer* framebuffer, size_t size) {
	struct external_mapping_result mapping = {.mapping_cap = CAP_ID_INVALID};
	struct framebuffer_map_response response;
	struct hal_paging_translation translation;
	syscall_result_t result;
	enum memory_type memory_type = MEMORY_TYPE_NORMAL;

	if (req->request_size < sizeof(struct framebuffer_map_request) ||
			!cap_kernel_response_fits(req, sizeof(response))) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
	if (hal_paging_query(hal_paging_kernel_space(), (uintptr_t)framebuffer->address, &translation)) {
		if (!hal_paging_memory_type_supported(translation.memory_type))
			return syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u);
		memory_type = translation.memory_type;
	}
	result = external_mapping_create(
			req, framebuffer->address, size, MEMORY_ACCESS_READ | MEMORY_ACCESS_WRITE, memory_type, &mapping);
	if (result.status != SYSCALL_STATUS_OK) return result;
	response = (struct framebuffer_map_response){
		.mapping_cap = mapping.mapping_cap,
		.address = mapping.address,
		.mapping_size = mapping.mapping_size,
		.data_offset = mapping.data_offset,
	};
	result = cap_kernel_write_response(req, &response, sizeof(response));
	if (result.status != SYSCALL_STATUS_OK) {
		(void)kernel_mapping_discard_unpublished(response.mapping_cap, req->caller);
	}
	return result;
}

static syscall_result_t framebuffer_handler(const struct cap_request* req) {
	struct boot_framebuffer framebuffer;
	size_t size;
	uint32_t operation;

	if (req->request == NULL || req->request_size < sizeof(operation))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	if (!framebuffer_get(&framebuffer, &size)) return syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u);
	memcpy(&operation, req->request, sizeof(operation));
	switch (operation) {
	case FRAMEBUFFER_OP_INFO:
		if ((req->rights & CAP_READ) != CAP_READ) return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		return framebuffer_info_handler(req, &framebuffer, size);
	case FRAMEBUFFER_OP_MAP:
		if ((req->rights & (CAP_READ | CAP_WRITE | CAP_MAP)) != (CAP_READ | CAP_WRITE | CAP_MAP)) {
			return syscall_result_error(SYSCALL_STATUS_DENIED, 0u);
		}
		return framebuffer_map_handler(req, &framebuffer, size);
	default:
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}
}

bool kernel_capability_boot_resources_init(void) {
	framebuffer_object_id = cap_object_create_kernel(KERNEL_RESOURCE_TYPE_FRAMEBUFFER, framebuffer_handler, NULL);
	return framebuffer_object_id != CAP_OBJECT_ID_INVALID;
}

bool kernel_capability_framebuffer_available(void) {
	struct boot_framebuffer framebuffer;
	size_t size;

	struct external_mapping_layout layout;

	return framebuffer_object_id != CAP_OBJECT_ID_INVALID && framebuffer_get(&framebuffer, &size) &&
	       external_mapping_layout(framebuffer.address, size, &layout);
}

cap_id_t kernel_capability_framebuffer_grant(process_id_t recipient) {
	if (!kernel_capability_framebuffer_available()) return CAP_ID_INVALID;
	return cap_create(framebuffer_object_id, recipient, CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DELEGATE, NULL);
}
