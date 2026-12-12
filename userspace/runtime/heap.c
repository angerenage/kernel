#include <base/heap.h>

#include <system/capability.h>
#include <system/memory.h>
#include <system/process.h>
#include <runtime/heap.h>

uintptr_t runtime_heap_base;
size_t runtime_heap_size;
size_t runtime_heap_used_size;
size_t runtime_heap_granule;
cap_id_t runtime_heap_address_space_cap = CAP_ID_INVALID;
cap_id_t runtime_heap_memory_allocator_cap = CAP_ID_INVALID;
bool runtime_heap_configured;

bool runtime_heap_growth_rollback(void);

static bool runtime_heap_cap_drop(cap_id_t* capability) {
	syscall_status_t status;

	if (capability == NULL || *capability == CAP_ID_INVALID) return true;
	status = cap_drop(*capability);
	*capability = CAP_ID_INVALID;
	return syscall_status_is_success(status);
}

static void runtime_heap_reset(void) {
	runtime_heap_base = 0u;
	runtime_heap_size = 0u;
	runtime_heap_used_size = 0u;
	runtime_heap_granule = 0u;
	runtime_heap_address_space_cap = CAP_ID_INVALID;
	runtime_heap_memory_allocator_cap = CAP_ID_INVALID;
	runtime_heap_configured = false;
}

bool runtime_heap_init(const struct process_startup_info* startup) {
	struct self_info self = {
		.self_cap = CAP_ID_INVALID,
		.address_space_cap = CAP_ID_INVALID,
		.main_thread_cap = CAP_ID_INVALID,
	};
	struct address_space_info address_space;
	bool valid;
	bool grants_released;

	if (startup == NULL || startup->heap_base == 0u || startup->heap_size == 0u ||
			startup->memory_allocator_cap == CAP_ID_INVALID || runtime_heap_configured ||
			!runtime_heap_growth_rollback())
		return false;
	valid = syscall_status_is_success(process_self_info(&self));
	if (valid) valid = syscall_status_is_success(address_space_info(self.address_space_cap, &address_space));
	if (valid)
		valid = address_space.kind == ADDRESS_SPACE_KIND_PROCESS && address_space.minimum_mapping_size != 0u &&
		        (address_space.minimum_mapping_size & (address_space.minimum_mapping_size - 1u)) == 0u &&
		        (startup->heap_base & (address_space.minimum_mapping_size - 1u)) == 0u &&
		        (startup->heap_size & (address_space.minimum_mapping_size - 1u)) == 0u;
	grants_released = runtime_heap_cap_drop(&self.self_cap);
	grants_released = runtime_heap_cap_drop(&self.main_thread_cap) && grants_released;
	grants_released = runtime_heap_cap_drop(&self.domain_cap) && grants_released;
	if (!valid || !grants_released) {
		(void)runtime_heap_cap_drop(&self.address_space_cap);
		return false;
	}
	runtime_heap_base = startup->heap_base;
	runtime_heap_size = startup->heap_size;
	runtime_heap_used_size = 0u;
	runtime_heap_granule = address_space.minimum_mapping_size;
	runtime_heap_address_space_cap = self.address_space_cap;
	runtime_heap_memory_allocator_cap = startup->memory_allocator_cap;
	runtime_heap_configured = true;
	if (heap_init()) return true;
	(void)runtime_heap_growth_rollback();
	(void)runtime_heap_cap_drop(&runtime_heap_address_space_cap);
	runtime_heap_reset();
	return false;
}

bool runtime_heap_is_configured(void) {
	return runtime_heap_configured;
}
