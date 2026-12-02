#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <firmware/dt.h>
#include <hal/device_tree.h>

#include <criterion/criterion.h>

enum { TEST_ROOT = 1u, TEST_CPUS = 2u, TEST_SOC = 3u };

struct dt_node dt_root(void) {
	return (struct dt_node){.id = TEST_ROOT};
}

bool dt_node_valid(struct dt_node node) {
	return node.id == TEST_ROOT || node.id == TEST_CPUS || node.id == TEST_SOC;
}

struct dt_node dt_node_child(struct dt_node node) {
	return node.id == TEST_ROOT ? (struct dt_node){.id = TEST_CPUS} : DT_NODE_INVALID;
}

struct dt_node dt_node_next(struct dt_node node) {
	return node.id == TEST_CPUS ? (struct dt_node){.id = TEST_SOC} : DT_NODE_INVALID;
}

const char* dt_node_name(struct dt_node node) {
	if (node.id == TEST_ROOT) return "";
	if (node.id == TEST_CPUS) return "cpus@0";
	if (node.id == TEST_SOC) return "soc";
	return NULL;
}

bool dt_node_compatible(struct dt_node node, const char* compatible) {
	(void)node;
	(void)compatible;
	return false;
}

#define EMPTY_PROVIDER(name)                                                                                           \
	size_t name(struct hal_device_tree_consumed_node* nodes, size_t capacity) {                                        \
		(void)nodes;                                                                                                   \
		(void)capacity;                                                                                                \
		return 0u;                                                                                                     \
	}

EMPTY_PROVIDER(riscv64_plic_device_tree_consumed_nodes)
EMPTY_PROVIDER(riscv64_aplic_device_tree_consumed_nodes)
EMPTY_PROVIDER(riscv64_imsic_device_tree_consumed_nodes)
EMPTY_PROVIDER(riscv64_iommu_device_tree_consumed_nodes)
EMPTY_PROVIDER(riscv64_cache_device_tree_consumed_nodes)
EMPTY_PROVIDER(riscv64_serial_device_tree_consumed_nodes)

bool riscv64_plic_device_tree_interrupt(const uint32_t* cells, size_t cell_count, uint32_t* out_local_source_id,
		enum hal_interrupt_trigger* out_trigger, enum hal_interrupt_polarity* out_polarity) {
	(void)cells;
	(void)cell_count;
	(void)out_local_source_id;
	(void)out_trigger;
	(void)out_polarity;
	return false;
}

bool riscv64_aplic_device_tree_interrupt(const uint32_t* cells, size_t cell_count, uint32_t* out_local_source_id,
		enum hal_interrupt_trigger* out_trigger, enum hal_interrupt_polarity* out_polarity) {
	(void)cells;
	(void)cell_count;
	(void)out_local_source_id;
	(void)out_trigger;
	(void)out_polarity;
	return false;
}

Test(riscv64_device_tree_consumption, hides_the_kernel_read_cpu_description_subtree) {
	struct hal_device_tree_consumed_node record = {0};

	cr_assert_eq(hal_device_tree_consumed_nodes(NULL, 0u), 1u);
	cr_assert_eq(hal_device_tree_consumed_nodes(&record, 1u), 1u);
	cr_assert_eq(record.node.id, TEST_CPUS);
	cr_assert_eq(record.kind, HAL_DEVICE_TREE_REFERENCE_UNSUPPORTED);
	cr_assert_eq(record.value, 0u);
	cr_assert_eq(record.specifier_cells, 0u);
}
