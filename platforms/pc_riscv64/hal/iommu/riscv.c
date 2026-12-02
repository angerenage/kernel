#include "riscv.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <hal/hcf.h>
#include <hal/iommu.h>
#include <core/pmm.h>

#include "../../../iommu_page_table.h"

#define RI_CAP 0x000u
#define RI_FCTL 0x008u
#define RI_DDTP 0x010u
#define RI_CQB 0x018u
#define RI_CQH 0x020u
#define RI_CQT 0x024u
#define RI_FQB 0x028u
#define RI_FQH 0x030u
#define RI_FQT 0x034u
#define RI_CQCSR 0x048u
#define RI_FQCSR 0x04cu
#define RI_PQCSR 0x050u
#define RI_REGISTER_SPACE_SIZE 0x1000u
#define RI_CQEN (1u << 0u)
#define RI_FQEN (1u << 0u)
#define RI_FQ_ERROR ((1u << 8u) | (1u << 9u))
#define RI_CQON (1u << 16u)
#define RI_CQBUSY (1u << 17u)
#define RI_DDTP_BUSY (1ull << 4u)
#define RI_DDTP_1LVL 2u
#define RI_DDTP_2LVL 3u
#define RI_DDTP_3LVL 4u
#define RI_QUEUE_LOG2 8u
#define RI_FAULT_SIZE 32u
#define RI_WAIT_LIMIT 1000000u
#define RI_CMD_IOTINVAL 1u
#define RI_CMD_IOFENCE 2u
#define RI_CMD_IODIR 3u
#define RI_CMD_IOFENCE_PR (1ull << 12u)
#define RI_CMD_IOFENCE_PW (1ull << 13u)

struct ri_command {
	uint64_t word[2];
};
struct ri_ddt_path {
	uint64_t* table[3];
	uint16_t index[3];
	uint8_t depth;
	bool hierarchy_changed;
};

static void ri_lock(struct hal_iommu_controller_state* c) {
	while (__atomic_exchange_n(&c->operation_lock, 1u, __ATOMIC_ACQUIRE) != 0u) __asm__ volatile("nop" : : : "memory");
}

static void ri_unlock(struct hal_iommu_controller_state* c) {
	__atomic_store_n(&c->operation_lock, 0u, __ATOMIC_RELEASE);
}

static inline volatile uint8_t* ri_regs(const struct hal_iommu_controller_state* c) {
	return (volatile uint8_t*)c->registers;
}

static inline uint32_t ri_read32(const struct hal_iommu_controller_state* c, size_t offset) {
	return *(volatile uint32_t*)(ri_regs(c) + offset);
}

static inline uint64_t ri_read64(const struct hal_iommu_controller_state* c, size_t offset) {
	return *(volatile uint64_t*)(ri_regs(c) + offset);
}

static inline void ri_write32(const struct hal_iommu_controller_state* c, size_t offset, uint32_t value) {
	*(volatile uint32_t*)(ri_regs(c) + offset) = value;
}

static inline void ri_write64(const struct hal_iommu_controller_state* c, size_t offset, uint64_t value) {
	*(volatile uint64_t*)(ri_regs(c) + offset) = value;
}

static bool ri_wait32(const struct hal_iommu_controller_state* c, size_t offset, uint32_t mask, uint32_t value) {
	for (size_t n = 0u; n < RI_WAIT_LIMIT; n++) {
		if ((ri_read32(c, offset) & mask) == value) return true;
		__asm__ volatile("nop" : : : "memory");
	}
	return false;
}

static bool ri_wait_ddtp(const struct hal_iommu_controller_state* c) {
	for (size_t n = 0u; n < RI_WAIT_LIMIT; n++) {
		if ((ri_read64(c, RI_DDTP) & RI_DDTP_BUSY) == 0u) return true;
		__asm__ volatile("nop" : : : "memory");
	}
	return false;
}

static struct iommu_pt_format ri_format(const struct hal_iommu_controller_state* c) {
	uint8_t levels = c->io_address_bits == 57u ? 5u : c->io_address_bits == 48u ? 4u : 3u;
	return (struct iommu_pt_format){
		.kind = IOMMU_PT_RISCV,
		.address_mask = c->address_mask,
		.leaf_size_mask = c->leaf_size_mask,
		.levels = levels,
		.io_address_bits = c->io_address_bits,
		.physical_address_bits = c->physical_address_bits
	};
}

static bool ri_queue(struct hal_iommu_controller_state* c, struct ri_command command) {
	uint32_t entries = 1u << c->command_queue_log2_entries;
	for (size_t n = 0u; n < RI_WAIT_LIMIT; n++) {
		uint32_t next = (c->command_queue_tail + 1u) & (entries - 1u);
		if (next != (ri_read32(c, RI_CQH) & (entries - 1u))) {
			struct ri_command* queue = iommu_pt_phys_to_virt(c->command_queue_address);
			queue[c->command_queue_tail] = command;
			__asm__ volatile("fence w,o" : : : "memory");
			c->command_queue_tail = next;
			ri_write32(c, RI_CQT, next);
			return true;
		}
		__asm__ volatile("nop" : : : "memory");
	}
	return false;
}

static bool ri_complete(struct hal_iommu_controller_state* c) {
	if (!ri_queue(c, (struct ri_command){.word = {RI_CMD_IOFENCE | RI_CMD_IOFENCE_PR | RI_CMD_IOFENCE_PW, 0u}}))
		return false;
	for (size_t n = 0u; n < RI_WAIT_LIMIT; n++) {
		if (ri_read32(c, RI_CQH) == c->command_queue_tail) return true;
		__asm__ volatile("nop" : : : "memory");
	}
	return false;
}

static bool ri_queue_device_invalidation(struct hal_iommu_controller_state* c, uint32_t source_id) {
	return ri_queue(c, (struct ri_command){.word = {RI_CMD_IODIR | (1ull << 33u) | ((uint64_t)source_id << 40u), 0u}});
}

static bool ri_queue_ddt_invalidation(struct hal_iommu_controller_state* c) {
	return ri_queue(c, (struct ri_command){.word = {RI_CMD_IODIR, 0u}});
}

static bool ri_queue_pscid_invalidation(struct hal_iommu_controller_state* c, uint32_t pscid) {
	return ri_queue(c, (struct ri_command){.word = {RI_CMD_IOTINVAL | ((uint64_t)pscid << 12u) | (1ull << 32u), 0u}});
}

static bool ri_sync(void* context, uint32_t context_id, uint64_t io_address, size_t size, bool hierarchy_changed) {
	(void)io_address;
	(void)size;
	struct hal_iommu_controller_state* c = context;
	uint64_t command = RI_CMD_IOTINVAL | ((uint64_t)context_id << 12u) | (1ull << 32u);
	(void)hierarchy_changed;
	return ri_queue(c, (struct ri_command){.word = {command, 0u}}) && ri_complete(c);
}

static bool ri_table_empty(const uint64_t* table) {
	for (size_t i = 0u; i < 512u; i++)
		if ((table[i] & 1u) != 0u) return false;
	return true;
}

static void ri_indices(const struct hal_iommu_controller_state* c, uint32_t source_id, uint16_t index[3]) {
	if (c->device_context_size == 64u) {
		index[0] = source_id & 0x3fu;
		index[1] = (source_id >> 6u) & 0x1ffu;
		index[2] = (source_id >> 15u) & 0x1ffu;
	}
	else {
		index[0] = source_id & 0x7fu;
		index[1] = (source_id >> 7u) & 0x1ffu;
		index[2] = (source_id >> 16u) & 0xffu;
	}
}

static uint64_t* ri_device_context(
		struct hal_iommu_controller_state* c, uint32_t source_id, bool allocate, struct ri_ddt_path* out_path) {
	uint16_t index[3];
	ri_indices(c, source_id, index);
	uint64_t* table = iommu_pt_phys_to_virt(c->device_directory_address);
	struct ri_ddt_path path = {.depth = c->device_directory_levels};
	uint64_t* allocated_parent[2];
	uint16_t allocated_index[2];
	struct pmm_extent allocated_extent[2];
	uint8_t allocated_count = 0u;
	for (uint8_t depth = c->device_directory_levels; depth > 1u; depth--) {
		uint8_t slot = depth - 1u;
		path.table[slot] = table;
		path.index[slot] = index[slot];
		uint64_t entry = table[index[slot]];
		if ((entry & 1u) == 0u) {
			if (!allocate) return NULL;
			struct pmm_extent child = {0};
			if (!iommu_pt_allocate_table(c->table_allocation_size, &child) ||
					((uint64_t)child.address & ~c->address_mask) != 0u) {
				if (child.size != 0u) (void)pmm_free(child);
				goto fail;
			}
			allocated_parent[allocated_count] = table;
			allocated_index[allocated_count] = index[slot];
			allocated_extent[allocated_count] = child;
			allocated_count++;
			path.hierarchy_changed = true;
			entry = ((uint64_t)child.address >> 2u) | 1u;
			table[index[slot]] = entry;
			__asm__ volatile("fence w,w" : : : "memory");
		}
		table = iommu_pt_phys_to_virt((uintptr_t)((entry >> 10u) << 12u));
	}
	path.table[0] = table;
	path.index[0] = index[0];
	if (out_path != NULL) *out_path = path;
	return (uint64_t*)((uint8_t*)table + (size_t)index[0] * c->device_context_size);

fail:
	for (uint8_t i = allocated_count; i != 0u; i--) {
		uint8_t index = i - 1u;
		allocated_parent[index][allocated_index[index]] = 0u;
		__asm__ volatile("fence w,w" : : : "memory");
	}
	if (!ri_queue_ddt_invalidation(c) || !ri_complete(c)) hcf();
	for (uint8_t i = 0u; i < allocated_count; i++) (void)pmm_free(allocated_extent[i]);
	return NULL;
}

static void ri_reclaim_ddt(struct hal_iommu_controller_state* c, const struct ri_ddt_path* path) {
	struct pmm_extent retired[2] = {0};
	size_t retired_count = 0u;
	for (uint8_t depth = 1u; depth < path->depth; depth++) {
		uint64_t* child = path->table[depth - 1u];
		if (!ri_table_empty(child)) break;
		uint64_t* parent = path->table[depth];
		uintptr_t address = (uintptr_t)((parent[path->index[depth]] >> 10u) << 12u);
		parent[path->index[depth]] = 0u;
		retired[retired_count++] = (struct pmm_extent){address, c->table_allocation_size};
	}
	if (retired_count == 0u) return;
	__asm__ volatile("fence w,o" : : : "memory");
	if (!ri_queue_ddt_invalidation(c) || !ri_complete(c)) hcf();
	for (size_t i = 0u; i < retired_count; i++) (void)pmm_free(retired[i]);
}

static bool ri_disable_queues(struct hal_iommu_controller_state* c) {
	if (!ri_wait_ddtp(c)) return false;
	ri_write64(c, RI_DDTP, 0u);
	if (!ri_wait_ddtp(c)) return false;
	ri_write32(c, RI_CQCSR, 0u);
	ri_write32(c, RI_FQCSR, 0u);
	ri_write32(c, RI_PQCSR, 0u);
	bool command_stopped = ri_wait32(c, RI_CQCSR, RI_CQON | RI_CQBUSY, 0u);
	bool fault_stopped = ri_wait32(c, RI_FQCSR, RI_CQON | RI_CQBUSY, 0u);
	bool page_stopped = ri_wait32(c, RI_PQCSR, RI_CQON | RI_CQBUSY, 0u);
	return command_stopped && fault_stopped && page_stopped;
}

static bool ri_source_valid(const struct hal_iommu_controller_state* c, uint32_t source_id) {
	return c != NULL && c->initialized && source_id < (1u << c->source_id_bits);
}

bool riscv_iommu_controller_init(struct hal_iommu_controller_state* c,
		const struct hal_iommu_controller_descriptor* descriptor, struct hal_iommu_info* out_info) {
	const struct pmm_info* pmm = pmm_info();
	struct pmm_extent directory = {0}, commands = {0}, faults = {0};
	if (c == NULL || descriptor == NULL || out_info == NULL || pmm == NULL ||
			descriptor->kind != HAL_IOMMU_KIND_RISCV || descriptor->register_address == 0u ||
			!iommu_pt_map_mmio(descriptor->register_address, RI_REGISTER_SPACE_SIZE))
		return false;
	*c = (struct hal_iommu_controller_state){.registers = iommu_pt_phys_to_virt(descriptor->register_address)};
	uint64_t cap = ri_read64(c, RI_CAP);
	uint8_t version = cap & 0xffu, physical_bits = (cap >> 32u) & 0x3fu, io_bits, pt_levels;
	if (version == 0u || physical_bits < 32u || physical_bits > 56u) return false;
	if ((cap & (1ull << 11u)) != 0u) {
		io_bits = 57u;
		pt_levels = 5u;
	}
	else if ((cap & (1ull << 10u)) != 0u) {
		io_bits = 48u;
		pt_levels = 4u;
	}
	else if ((cap & (1ull << 9u)) != 0u) {
		io_bits = 39u;
		pt_levels = 3u;
	}
	else return false;
	size_t allocation_size = pmm->allocation_granule > 4096u ? pmm->allocation_granule : 4096u;
	if (!iommu_pt_allocate_table(allocation_size, &directory) ||
			!iommu_pt_allocate_table(
					allocation_size > ((size_t)16u << RI_QUEUE_LOG2) ? allocation_size : ((size_t)16u << RI_QUEUE_LOG2),
					&commands) ||
			!iommu_pt_allocate_table(allocation_size > ((size_t)RI_FAULT_SIZE << RI_QUEUE_LOG2)
											 ? allocation_size
											 : ((size_t)RI_FAULT_SIZE << RI_QUEUE_LOG2),
					&faults))
		goto fail;
	uint64_t address_mask = ((1ull << physical_bits) - 1u) & ~0xfffull;
	if (((directory.address | commands.address | faults.address) & ~address_mask) != 0u) goto fail;
	c->device_directory_address = directory.address;
	c->device_directory_size = directory.size;
	c->command_queue_address = commands.address;
	c->command_queue_size = commands.size;
	c->fault_queue_address = faults.address;
	c->fault_queue_size = faults.size;
	c->table_allocation_size = allocation_size;
	c->capabilities = cap;
	c->address_mask = address_mask;
	c->io_address_bits = io_bits;
	c->physical_address_bits = physical_bits;
	c->context_id_bits = 20u;
	c->device_context_size = (cap & (1ull << 22u)) != 0u ? 64u : 32u;
	c->command_queue_log2_entries = RI_QUEUE_LOG2;
	c->fault_queue_log2_entries = RI_QUEUE_LOG2;
	for (uint8_t level = 0u; level < pt_levels; level++) c->leaf_size_mask |= 1ull << (12u + 9u * level);
	if (!ri_disable_queues(c)) goto fail;
	ri_write32(c, RI_FCTL, 0u);
	if ((ri_read32(c, RI_FCTL) & 7u) != 0u) goto fail;
	ri_write64(c, RI_CQB, ((uint64_t)commands.address >> 2u) | (RI_QUEUE_LOG2 - 1u));
	ri_write32(c, RI_CQT, 0u);
	ri_write32(c, RI_CQCSR, RI_CQEN);
	if (!ri_wait32(c, RI_CQCSR, RI_CQON, RI_CQON)) goto fail;
	ri_write64(c, RI_FQB, ((uint64_t)faults.address >> 2u) | (RI_QUEUE_LOG2 - 1u));
	ri_write32(c, RI_FQH, 0u);
	ri_write32(c, RI_FQCSR, RI_FQEN);
	if (!ri_wait32(c, RI_FQCSR, RI_CQON, RI_CQON)) goto fail;
	for (uint8_t mode = RI_DDTP_3LVL; mode >= RI_DDTP_1LVL; mode--) {
		ri_write64(c, RI_DDTP, ((uint64_t)directory.address >> 2u) | mode);
		if (ri_wait_ddtp(c) && (ri_read64(c, RI_DDTP) & 0xfu) == mode) {
			c->device_directory_levels = mode - 1u;
			break;
		}
	}
	if (c->device_directory_levels == 0u) goto fail;
	c->source_id_bits = c->device_context_size == 64u ? (uint8_t)(6u + 9u * (c->device_directory_levels - 1u))
	                                                  : (uint8_t)(7u + 9u * (c->device_directory_levels - 1u));
	if (c->source_id_bits > 24u) c->source_id_bits = 24u;
	c->initialized = true;
	*out_info = (struct hal_iommu_info){
		HAL_IOMMU_KIND_RISCV, 4096u, c->leaf_size_mask, io_bits, physical_bits, 20u, c->source_id_bits
	};
	return true;
fail:
	if (!ri_disable_queues(c)) hcf();
	if (faults.size != 0u) (void)pmm_free(faults);
	if (commands.size != 0u) (void)pmm_free(commands);
	if (directory.size != 0u) (void)pmm_free(directory);
	*c = (struct hal_iommu_controller_state){0};
	return false;
}

void riscv_iommu_controller_deinit(struct hal_iommu_controller_state* c) {
	if (c == NULL || !c->initialized || c->device_count != 0u) return;
	ri_lock(c);
	if (!ri_disable_queues(c)) hcf();
	c->initialized = false;
	(void)pmm_free((struct pmm_extent){c->fault_queue_address, c->fault_queue_size});
	(void)pmm_free((struct pmm_extent){c->command_queue_address, c->command_queue_size});
	(void)pmm_free((struct pmm_extent){c->device_directory_address, c->device_directory_size});
	ri_unlock(c);
}

enum hal_iommu_fault_poll_result riscv_iommu_fault_poll(
		struct hal_iommu_controller_state* c, struct hal_iommu_fault_record* out_fault) {
	if (c == NULL || !c->initialized || out_fault == NULL || c->fault_queue_size == 0u) return HAL_IOMMU_FAULT_FAILED;
	if ((ri_read32(c, RI_FQCSR) & RI_FQ_ERROR) != 0u) return HAL_IOMMU_FAULT_FAILED;
	uint32_t entries = 1u << c->fault_queue_log2_entries;
	uint32_t head = ri_read32(c, RI_FQH) & (entries - 1u);
	uint32_t tail = ri_read32(c, RI_FQT) & (entries - 1u);
	if (head == tail) return HAL_IOMMU_FAULT_EMPTY;
	const uint64_t* queue = iommu_pt_phys_to_virt(c->fault_queue_address);
	const uint64_t* record = queue + (size_t)head * 4u;
	__asm__ volatile("fence r,r" : : : "memory");
	uint64_t word0 = record[0];
	uint64_t address = record[2];
	uint64_t value2 = record[3];
	*out_fault = (struct hal_iommu_fault_record){
		.source_id = (uint32_t)(word0 >> 40u),
		.address = address,
		.reason = word0 & 0xfffu,
		.flags = ((word0 >> 12u) & 0x0fffffffu) | (value2 != 0u ? (1ull << 63u) : 0u),
	};
	ri_write32(c, RI_FQH, (head + 1u) & (entries - 1u));
	return HAL_IOMMU_FAULT_RECORD;
}

bool riscv_iommu_mapping_supported(const struct hal_iommu_controller_state* c, uint64_t access) {
	if (c == NULL || !c->initialized) return false;
	struct iommu_pt_format f = ri_format(c);
	return iommu_pt_access_supported(&f, access);
}

bool riscv_iommu_space_init(
		struct hal_iommu_controller_state* c, uint32_t context_id, struct hal_iommu_space_state* space) {
	if (c == NULL || !c->initialized || space == NULL || context_id >= (1u << 20u)) return false;
	ri_lock(c);
	struct iommu_pt_format f = ri_format(c);
	bool ok = iommu_pt_space_init(&f, (uintptr_t)c, context_id, space);
	ri_unlock(c);
	return ok;
}

void riscv_iommu_space_deinit(struct hal_iommu_controller_state* c, struct hal_iommu_space_state* space) {
	if (c == NULL || space == NULL || space->table.controller_identity != (uintptr_t)c) return;
	ri_lock(c);
	struct iommu_pt_format f = ri_format(c);
	iommu_pt_space_deinit(&f, space);
	ri_unlock(c);
}

bool riscv_iommu_map(struct hal_iommu_controller_state* c, struct hal_iommu_space_state* space,
		const struct hal_iommu_map_request* request) {
	if (c == NULL || !c->initialized || space == NULL || space->table.controller_identity != (uintptr_t)c) return false;
	ri_lock(c);
	struct iommu_pt_format f = ri_format(c);
	bool ok = iommu_pt_map(&f, space, request, ri_sync, c);
	ri_unlock(c);
	return ok;
}

bool riscv_iommu_unmap(
		struct hal_iommu_controller_state* c, struct hal_iommu_space_state* space, uint64_t io_address, size_t size) {
	if (c == NULL || !c->initialized || space == NULL || space->table.controller_identity != (uintptr_t)c) return false;
	ri_lock(c);
	struct iommu_pt_format f = ri_format(c);
	bool ok = iommu_pt_unmap(&f, space, io_address, size, ri_sync, c);
	ri_unlock(c);
	return ok;
}

bool riscv_iommu_protect(struct hal_iommu_controller_state* c, struct hal_iommu_space_state* space, uint64_t io_address,
		size_t size, uint64_t access) {
	if (c == NULL || !c->initialized || space == NULL || space->table.controller_identity != (uintptr_t)c) return false;
	ri_lock(c);
	struct iommu_pt_format f = ri_format(c);
	bool ok = iommu_pt_protect(&f, space, io_address, size, access, ri_sync, c);
	ri_unlock(c);
	return ok;
}

bool riscv_iommu_attach(struct hal_iommu_controller_state* c, struct hal_iommu_space_state* space, uint32_t source_id,
		struct hal_iommu_attachment_state* attachment) {
	if (!ri_source_valid(c, source_id) || space == NULL || !space->table.initialized ||
			space->table.controller_identity != (uintptr_t)c || attachment == NULL || attachment->initialized)
		return false;
	ri_lock(c);
	struct ri_ddt_path path;
	uint64_t* dc = ri_device_context(c, source_id, true, &path);
	if (dc == NULL) {
		ri_unlock(c);
		return false;
	}
	uint8_t mode = c->io_address_bits == 57u ? 10u : c->io_address_bits == 48u ? 9u : 8u;
	uint64_t iosatp = ((uint64_t)mode << 60u) | ((uint64_t)space->table.root_address >> 12u);
	if ((dc[0] & 1u) != 0u) {
		ri_unlock(c);
		return false;
	}
	dc[1] = 0u;
	dc[2] = (uint64_t)space->table.context_id << 12u;
	dc[3] = iosatp;
	if (c->device_context_size == 64u) dc[4] = dc[5] = dc[6] = dc[7] = 0u;
	__asm__ volatile("fence w,w" : : : "memory");
	dc[0] = 1u;
	__asm__ volatile("fence w,o" : : : "memory");
	if ((path.hierarchy_changed && !ri_queue_ddt_invalidation(c)) || !ri_queue_device_invalidation(c, source_id) ||
			!ri_complete(c))
		hcf();
	c->device_count++;
	*attachment = (struct hal_iommu_attachment_state){
		.initialized = true, .controller_identity = (uintptr_t)c, .source_id = source_id
	};
	ri_unlock(c);
	return true;
}

bool riscv_iommu_detach(
		struct hal_iommu_controller_state* c, uint32_t source_id, struct hal_iommu_attachment_state* attachment) {
	if (!ri_source_valid(c, source_id) || attachment == NULL || !attachment->initialized ||
			attachment->controller_identity != (uintptr_t)c || attachment->source_id != source_id)
		return false;
	ri_lock(c);
	struct ri_ddt_path path;
	uint64_t* dc = ri_device_context(c, source_id, false, &path);
	if (dc == NULL || (dc[0] & 1u) == 0u) {
		ri_unlock(c);
		return false;
	}
	dc[0] = 0u;
	__asm__ volatile("fence w,o" : : : "memory");
	uint32_t old_pscid = (uint32_t)((dc[2] >> 12u) & 0xfffffu);
	uint64_t old_fsc = dc[3];
	if (!ri_queue_device_invalidation(c, source_id) ||
			((old_fsc >> 60u) != 0u && !ri_queue_pscid_invalidation(c, old_pscid)) || !ri_complete(c))
		hcf();
	memset(dc, 0, c->device_context_size);
	ri_reclaim_ddt(c, &path);
	c->device_count--;
	*attachment = (struct hal_iommu_attachment_state){0};
	ri_unlock(c);
	return true;
}
