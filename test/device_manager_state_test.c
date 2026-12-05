#include <stddef.h>

#include <base/cap.h>
#include <base/syscall.h>

#include <system/process.h>

#include <criterion/criterion.h>

#include "../userspace/programs/device_manager/src/device.h"

static syscall_status_t validation_status;
static bool validation_result;
static cap_id_t validated_process;
static cap_id_t validated_capability;
static cap_rights_t validated_rights;

struct unpublish_context {
	uint64_t fail_object;
	size_t calls;
};

syscall_status_t cap_drop(cap_id_t cap) {
	return cap == CAP_ID_INVALID ? SYSCALL_STATUS_BAD_ARGUMENT : SYSCALL_STATUS_OK;
}

syscall_status_t process_validate_capability(
		cap_id_t process_cap, cap_id_t capability, cap_rights_t rights, bool* out_valid) {
	validated_process = process_cap;
	validated_capability = capability;
	validated_rights = rights;
	*out_valid = validation_result;
	return validation_status;
}

static void reset_validation(void) {
	validation_status = SYSCALL_STATUS_OK;
	validation_result = true;
	validated_process = CAP_ID_INVALID;
	validated_capability = CAP_ID_INVALID;
	validated_rights = 0u;
}

static syscall_status_t unpublish_device(void* opaque, uint64_t object_id) {
	struct unpublish_context* context = opaque;
	context->calls++;
	return object_id == context->fail_object ? SYSCALL_STATUS_FAILED : SYSCALL_STATUS_OK;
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

Test(device_manager_state, combined_property_failure_leaves_builder_unchanged) {
	struct dm_state state;
	struct dm_builder* builder = NULL;
	const uint8_t invalid_boolean = 2u;
	const uint8_t valid_boolean = 1u;

	dm_state_init(&state);
	cr_assert_eq(dm_builder_begin(&state, NULL, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_property(builder,
						 "enabled",
						 sizeof("enabled") - 1u,
						 DEVICE_PROPERTY_BOOLEAN,
						 1u,
						 &invalid_boolean,
						 sizeof(invalid_boolean)),
			SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_null(builder->active_property);
	cr_assert_null(builder->properties);
	cr_assert_eq(builder->property_count, 0u);
	cr_assert_eq(dm_builder_add_property(builder,
						 "enabled",
						 sizeof("enabled") - 1u,
						 DEVICE_PROPERTY_BOOLEAN,
						 1u,
						 &valid_boolean,
						 sizeof(valid_boolean)),
			SYSCALL_STATUS_OK);
	cr_assert_eq(builder->property_count, 1u);
	dm_state_deinit(&state);
}

Test(device_manager_state, child_commit_requires_unique_nonempty_name) {
	struct dm_state state;
	struct dm_device* root;
	struct dm_device* first = NULL;
	struct dm_builder* builder = NULL;

	dm_state_init(&state);
	root = commit_root(&state);
	cr_assert_eq(dm_builder_begin(&state, root, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_compatible(builder, "test:child", sizeof("test:child") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_validate_commit(builder), SYSCALL_STATUS_BAD_ARGUMENT);
	dm_builder_abort(&state, builder);

	cr_assert_eq(dm_builder_begin(&state, root, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_set_name(builder, "port", sizeof("port") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_compatible(builder, "test:child", sizeof("test:child") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_commit(&state, builder, &first), SYSCALL_STATUS_OK);
	cr_assert_not_null(first);

	cr_assert_eq(dm_builder_begin(&state, root, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_set_name(builder, "port", sizeof("port") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_compatible(builder, "test:other", sizeof("test:other") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_validate_commit(builder), SYSCALL_STATUS_BAD_ARGUMENT);
	dm_state_deinit(&state);
}

Test(device_manager_state, resource_grant_must_match_manager_target_and_exact_rights) {
	struct dm_state state;
	struct dm_builder* builder = NULL;

	reset_validation();
	dm_state_init(&state);
	cr_assert_eq(dm_builder_begin(&state, NULL, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	validation_result = false;
	cr_assert_eq(dm_builder_add_resource(builder, 9u, "interrupt", sizeof("interrupt") - 1u, 17u, CAP_CALL | CAP_READ),
			SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_null(builder->resources);
	validation_result = true;
	cr_assert_eq(dm_builder_add_resource(builder, 9u, "interrupt", sizeof("interrupt") - 1u, 17u, CAP_CALL | CAP_READ),
			SYSCALL_STATUS_OK);
	cr_assert_eq(validated_process, 9u);
	cr_assert_eq(validated_capability, 17u);
	cr_assert_eq(validated_rights, CAP_CALL | CAP_READ | CAP_DELEGATE);
	cr_assert_eq(builder->resource_count, 1u);
	dm_state_deinit(&state);
}

Test(device_manager_state, subtree_state_survives_partial_unpublication_failure) {
	struct dm_state state;
	struct dm_device* root;
	struct dm_device* child = NULL;
	struct dm_builder* builder = NULL;
	struct unpublish_context context = {0};

	dm_state_init(&state);
	root = commit_root(&state);
	root->manager_cap = 11u;
	cr_assert_eq(dm_builder_begin(&state, root, NULL, 0u, &builder), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_set_name(builder, "child", sizeof("child") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_add_compatible(builder, "test:child", sizeof("test:child") - 1u), SYSCALL_STATUS_OK);
	cr_assert_eq(dm_builder_commit(&state, builder, &child), SYSCALL_STATUS_OK);
	child->manager_cap = 12u;

	context.fail_object = root->id;
	cr_assert_eq(dm_device_unpublish_subtree(root, unpublish_device, &context), SYSCALL_STATUS_FAILED);
	cr_assert_eq(context.calls, 2u);
	cr_assert_eq(root->manager_cap, 11u);
	cr_assert_eq(child->manager_cap, CAP_ID_INVALID);
	cr_assert_eq(root->first_child, child);
	cr_assert_eq(state.devices, root);

	context.fail_object = 0u;
	cr_assert_eq(dm_device_unpublish_subtree(root, unpublish_device, &context), SYSCALL_STATUS_OK);
	cr_assert_eq(context.calls, 3u);
	dm_device_release_subtree(&state, root);
	cr_assert_null(state.devices);
	cr_assert_null(state.devices_tail);
	dm_state_deinit(&state);
}
