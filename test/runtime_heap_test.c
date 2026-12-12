#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/address_space.h>
#include <base/cap.h>
#include <base/heap.h>
#include <base/process.h>
#include <base/startup.h>
#include <base/syscall.h>

#include <runtime/heap.h>

#define TEST_GRANULE 4096u
#define TEST_CAPACITY (64u * 1024u)

static uint8_t startup_heap[TEST_GRANULE] __attribute__((aligned(TEST_GRANULE)));
static uint8_t mapped_heap[TEST_CAPACITY] __attribute__((aligned(TEST_GRANULE)));
static bool process_info_succeeds;
static bool address_info_succeeds;
static bool allocation_succeeds;
static size_t process_info_calls;
static size_t allocation_size;
static size_t mapping_unmaps;
static cap_id_t dropped[16];
static size_t dropped_count;

bool runtime_heap_growth_rollback(void);
size_t runtime_heap_growth_mapping_count(void);

static void reset_mocks(void) {
	process_info_succeeds = true;
	address_info_succeeds = true;
	allocation_succeeds = false;
	allocation_size = 0u;
	mapping_unmaps = 0u;
	dropped_count = 0u;
}

static bool cap_was_dropped(cap_id_t capability) {
	for (size_t index = 0u; index < dropped_count; index++)
		if (dropped[index] == capability) return true;
	return false;
}

syscall_status_t process_self_info(struct self_info* out_info) {
	cap_id_t base = 100u + (cap_id_t)(10u * process_info_calls++);

	if (out_info != NULL) {
		*out_info = (struct self_info){
			.self_cap = base + 1u,
			.address_space_cap = base + 2u,
			.main_thread_cap = base + 3u,
			.domain_cap = base + 4u,
		};
	}
	return process_info_succeeds ? SYSCALL_STATUS_OK : SYSCALL_STATUS_FAILED;
}

syscall_status_t address_space_info(cap_id_t address_space_cap, struct address_space_info* out_info) {
	(void)address_space_cap;
	if (out_info != NULL) {
		*out_info = (struct address_space_info){
			.kind = ADDRESS_SPACE_KIND_PROCESS,
			.minimum_mapping_size = TEST_GRANULE,
		};
	}
	return address_info_succeeds ? SYSCALL_STATUS_OK : SYSCALL_STATUS_FAILED;
}

syscall_status_t cap_drop(cap_id_t capability) {
	if (dropped_count < sizeof(dropped) / sizeof(dropped[0])) dropped[dropped_count++] = capability;
	return SYSCALL_STATUS_OK;
}

syscall_status_t memory_allocator_alloc(cap_id_t allocator_cap, size_t size, cap_id_t* out_memory_cap) {
	(void)allocator_cap;
	allocation_size = size;
	if (out_memory_cap != NULL) *out_memory_cap = allocation_succeeds ? 500u : CAP_ID_INVALID;
	return allocation_succeeds ? SYSCALL_STATUS_OK : SYSCALL_STATUS_FAILED;
}

syscall_status_t address_space_map(cap_id_t address_space_cap, cap_id_t memory_cap, memory_access_t access,
		uintptr_t address, size_t alignment, size_t guard_before, size_t guard_after,
		struct address_space_map_response* out_response) {
	(void)address_space_cap;
	(void)memory_cap;
	(void)access;
	(void)address;
	(void)alignment;
	(void)guard_before;
	(void)guard_after;
	if (allocation_size > sizeof(mapped_heap) || out_response == NULL) return SYSCALL_STATUS_FAILED;
	*out_response = (struct address_space_map_response){
		.mapping_cap = 700u,
		.address = (uintptr_t)mapped_heap,
	};
	return SYSCALL_STATUS_OK;
}

syscall_status_t mapping_unmap(cap_id_t mapping_cap) {
	if (mapping_cap != 700u) return SYSCALL_STATUS_BAD_ARGUMENT;
	mapping_unmaps++;
	return SYSCALL_STATUS_OK;
}

static struct process_startup_info startup(void) {
	return (struct process_startup_info){
		.heap_base = (uintptr_t)startup_heap,
		.heap_size = sizeof(startup_heap),
		.memory_allocator_cap = 900u,
	};
}

static bool failed_queries_release_every_self_grant(void) {
	struct process_startup_info info = startup();

	reset_mocks();
	process_info_succeeds = false;
	if (runtime_heap_init(&info)) return false;
	if (!cap_was_dropped(101u) || !cap_was_dropped(102u) || !cap_was_dropped(103u) || !cap_was_dropped(104u))
		return false;
	reset_mocks();
	address_info_succeeds = false;
	if (runtime_heap_init(&info)) return false;
	return cap_was_dropped(111u) && cap_was_dropped(112u) && cap_was_dropped(113u) && cap_was_dropped(114u);
}

static bool failed_initialization_can_retry(void) {
	struct process_startup_info info = startup();

	reset_mocks();
	if (runtime_heap_init(&info) || runtime_heap_is_configured()) return false;
	if (runtime_heap_base != 0u || runtime_heap_size != 0u || runtime_heap_used_size != 0u ||
			runtime_heap_granule != 0u || runtime_heap_address_space_cap != CAP_ID_INVALID ||
			runtime_heap_memory_allocator_cap != CAP_ID_INVALID)
		return false;
	if (!cap_was_dropped(121u) || !cap_was_dropped(122u) || !cap_was_dropped(123u) || !cap_was_dropped(124u))
		return false;
	reset_mocks();
	allocation_succeeds = true;
	if (!runtime_heap_init(&info) || !runtime_heap_is_configured()) return false;
	if (!cap_was_dropped(131u) || cap_was_dropped(132u) || !cap_was_dropped(133u) || !cap_was_dropped(134u) ||
			!cap_was_dropped(500u))
		return false;
	if (runtime_heap_address_space_cap != 132u || runtime_heap_memory_allocator_cap != 900u ||
			runtime_heap_growth_mapping_count() != 1u || allocation_size != HEAP_DEFAULT_GROW_SIZE)
		return false;
	if (!runtime_heap_growth_rollback() || runtime_heap_growth_mapping_count() != 0u || mapping_unmaps != 1u)
		return false;
	return true;
}

int main(void) {
	if (!failed_queries_release_every_self_grant()) return 1;
	if (!failed_initialization_can_retry()) return 2;
	return 0;
}
