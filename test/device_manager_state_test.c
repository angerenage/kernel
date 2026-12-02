#include <stddef.h>

#include <base/cap.h>
#include <base/syscall.h>

#include <criterion/criterion.h>

#include "../userspace/programs/device_manager/src/device.h"

syscall_status_t cap_drop(cap_id_t cap) {
	return cap == CAP_ID_INVALID ? SYSCALL_STATUS_BAD_ARGUMENT : SYSCALL_STATUS_OK;
}

static struct dm_device* commit_root(struct dm_state* state) {
	struct dm_builder* builder = NULL;
	struct dm_device* device = NULL;

	cr_assert_eq(dm_builder_begin(state, NULL, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_compatible(builder, "test:root", sizeof("test:root") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_commit(state, builder, &device), SYSCALL_STATUS_OK);
	cr_assert_not_null(device);
	return device;
}

Test(device_manager_state, root_transaction_abort_removes_commits_and_builders) {
	struct dm_state state;
	struct dm_builder* pending = NULL;

	dm_state_init(&state);
	(void)commit_root(&state);
	cr_assert_eq(dm_builder_begin(&state, NULL, NULL, 0u, &pending), SYSCALL_STATUS_OK);
	cr_assert(dm_state_abort_root_transaction(&state));
	cr_assert_null(state.devices);
	cr_assert_null(state.devices_tail);
	cr_assert_null(state.builders);
	cr_assert_gt(state.next_device_id, 1u);
	cr_assert_gt(state.next_builder_id, 1u);
	dm_state_deinit(&state);
}

Test(device_manager_state, root_transaction_abort_rejects_started_child_topology) {
	struct dm_state state;
	struct dm_device* root;
	struct dm_builder* child = NULL;

	dm_state_init(&state);
	root = commit_root(&state);
	cr_assert_eq(dm_builder_begin(&state, root, NULL, 0u, &child), SYSCALL_STATUS_OK);
	cr_assert_not(dm_state_abort_root_transaction(&state));
	cr_assert_not_null(state.devices);
	cr_assert_not_null(state.builders);
	dm_state_deinit(&state);
}
