#include <stdint.h>

#include <base/cap.h>
#include <base/channel.h>
#include <base/process.h>
#include <base/syscall.h>
#include <core/capability.h>
#include <core/channel.h>
#include <core/cpu.h>
#include <core/process.h>
#include <core/sched.h>
#include <core/thread.h>
#include <core/uthread.h>

#include <criterion/criterion.h>

#include "test_support.h"

static uintptr_t invalid_cap_output_pointer(void) {
	return UINTPTR_MAX - 3u;
}

static size_t cap_call_side_effect_count;

static syscall_result_t side_effecting_cap_handler(const struct cap_request* request) {
	const uint32_t response = 0x12345678u;

	cap_call_side_effect_count++;
	if (request == NULL || request->response == NULL || request->response_capacity < sizeof(response)) {
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);
	}

	memcpy(request->response, &response, sizeof(response));
	return syscall_result_ok(sizeof(response));
}

static struct process* make_current_process(const char* name) {
	struct process* process;
	struct uthread* main_thread;

	syscall_test_init_process_environment();
	capability_init();
	process = syscall_test_spawn_process(name);
	cr_assert_not_null(process);
	main_thread = process_main_thread(process);
	cr_assert_not_null(main_thread);
	sched_set_current(cpu_current(), &main_thread->thread);
	return process;
}

static void destroy_current_process(struct process* process) {
	struct uthread* main_thread;

	if (process == NULL) return;
	main_thread = process_main_thread(process);
	if (main_thread != NULL) thread_mark_zombie(&main_thread->thread);
	sched_set_current(cpu_current(), NULL);
	cr_assert(process_destroy(process), "failed to destroy capability syscall test process");
	syscall_test_reset_state();
}

Test(capability_syscall, publish_output_failure_rolls_back_new_capability_and_object) {
	struct process* process = make_current_process("cap/publish-rollback");
	struct channel* channel = channel_create(process_pid(process), false);
	const uint64_t object_id = 0x2001u;
	size_t objects_before;
	size_t caps_before;
	syscall_result_t result;

	cr_assert_not_null(channel);
	objects_before = capability_object_count();
	caps_before = capability_count();
	result = syscall_dispatch(SYSCALL_CAP_CREATE,
			(uintptr_t)channel->id,
			(uintptr_t)process_pid(process),
			(uintptr_t)object_id,
			(uintptr_t)CAP_READ,
			(uintptr_t)CAP_ID_INVALID,
			invalid_cap_output_pointer());

	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), caps_before, "failed publish left an unreachable capability record");
	cr_assert_eq(
			capability_object_count(), objects_before, "failed publish left a newly-created routing object behind");
	cr_assert_null(cap_object_lookup(channel, object_id));

	cr_assert_eq(channel_destroy(channel, process_pid(process)), CHANNEL_OK);
	destroy_current_process(process);
}

Test(capability_syscall, publish_output_failure_preserves_preexisting_object) {
	struct process* process = make_current_process("cap/publish-existing");
	struct channel* channel = channel_create(process_pid(process), false);
	const uint64_t object_id = 0x2002u;
	struct cap_object* object;
	cap_object_id_t object_record_id;
	size_t objects_before;
	size_t caps_before;
	syscall_result_t result;

	cr_assert_not_null(channel);
	object_record_id = cap_object_create(object_id, channel, NULL);
	object = cap_object_lookup(channel, object_id);
	cr_assert_neq(object_record_id, CAP_OBJECT_ID_INVALID);
	cr_assert_not_null(object);
	objects_before = capability_object_count();
	caps_before = capability_count();

	result = syscall_dispatch(SYSCALL_CAP_CREATE,
			(uintptr_t)channel->id,
			(uintptr_t)process_pid(process),
			(uintptr_t)object_id,
			(uintptr_t)CAP_READ,
			(uintptr_t)CAP_ID_INVALID,
			invalid_cap_output_pointer());
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), caps_before, "failed publish leaked a capability for a preexisting object");
	cr_assert_eq(capability_object_count(), objects_before, "rollback must preserve preexisting objects");
	cr_assert_eq(cap_object_lookup(channel, object_id), object);

	cr_assert(cap_object_destroy(object));
	cr_assert_eq(channel_destroy(channel, process_pid(process)), CHANNEL_OK);
	destroy_current_process(process);
}

Test(capability_syscall, delegate_output_failure_rolls_back_child_capability) {
	struct process* process = make_current_process("cap/delegate-rollback");
	cap_object_id_t object_id;
	cap_id_t source_id;
	size_t caps_before;
	syscall_result_t result;

	object_id = cap_object_create(0x2003u, NULL, NULL);
	cr_assert_neq(object_id, CAP_OBJECT_ID_INVALID);
	source_id = cap_create(object_id, process_pid(process), CAP_READ | CAP_DELEGATE, NULL);
	cr_assert_neq(source_id, CAP_ID_INVALID);
	caps_before = capability_count();

	result = syscall_dispatch(SYSCALL_CAP_DELEGATE,
			(uintptr_t)source_id,
			(uintptr_t)process_pid(process),
			(uintptr_t)CAP_READ,
			invalid_cap_output_pointer(),
			0u,
			0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), caps_before, "failed delegation left an unreachable child capability");

	cr_assert(cap_destroy_by_id(source_id));
	cr_assert(cap_object_destroy_with_id(object_id));
	destroy_current_process(process);
}

Test(capability_syscall, derive_output_failure_rolls_back_child_and_new_object) {
	struct process* process = make_current_process("cap/derive-rollback");
	struct channel* channel = channel_create(process_pid(process), false);
	cap_object_id_t base_object_id;
	cap_id_t base_cap_id;
	const uint64_t derived_object_id = 0x2005u;
	size_t objects_before;
	size_t caps_before;
	syscall_result_t result;

	cr_assert_not_null(channel);
	base_object_id = cap_object_create(0x2004u, channel, NULL);
	cr_assert_neq(base_object_id, CAP_OBJECT_ID_INVALID);
	base_cap_id = cap_create(base_object_id, process_pid(process), CAP_READ | CAP_DERIVE, NULL);
	cr_assert_neq(base_cap_id, CAP_ID_INVALID);
	objects_before = capability_object_count();
	caps_before = capability_count();

	result = syscall_dispatch(SYSCALL_CAP_CREATE,
			(uintptr_t)channel->id,
			(uintptr_t)process_pid(process),
			(uintptr_t)derived_object_id,
			(uintptr_t)CAP_READ,
			invalid_cap_output_pointer(),
			(uintptr_t)base_cap_id);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), caps_before, "failed derive left an unreachable child capability");
	cr_assert_eq(
			capability_object_count(), objects_before, "failed derive left its newly-created derived object behind");
	cr_assert_null(cap_object_lookup(channel, derived_object_id));

	cr_assert(cap_destroy_by_id(base_cap_id));
	cr_assert(cap_object_destroy_with_id(base_object_id));
	cr_assert_eq(channel_destroy(channel, process_pid(process)), CHANNEL_OK);
	destroy_current_process(process);
}

Test(capability_syscall, derive_requires_owned_destination_and_explicit_authority) {
	struct process* process = make_current_process("cap/derive-cross-provider");
	struct process* provider = syscall_test_spawn_process("cap/foreign-provider");
	cr_assert_not_null(provider);
	process_id_t pid = process_pid(process);
	process_id_t provider_pid = process_pid(provider);
	struct channel* foreign = channel_create(provider_pid, false);
	struct channel* owned = channel_create(pid, false);
	cr_assert_not_null(foreign);
	cr_assert_not_null(owned);
	cap_object_id_t base_object = cap_object_create(0x2010u, foreign, NULL);
	cr_assert_neq(base_object, CAP_OBJECT_ID_INVALID);
	cap_id_t base = cap_create(base_object, pid, CAP_DERIVE | CAP_REVOKE, NULL);
	cap_id_t restricted = cap_create(base_object, pid, CAP_READ, NULL);
	cap_id_t unrelated = cap_create(base_object, provider_pid, CAP_DERIVE, NULL);
	cr_assert_neq(base, CAP_ID_INVALID);
	cr_assert_neq(restricted, CAP_ID_INVALID);
	cr_assert_neq(unrelated, CAP_ID_INVALID);
	const cap_rights_t rights = CAP_CALL | CAP_WRITE | CAP_DELEGATE;
	const uint64_t object_id = 0x2011u;
	size_t caps_before = capability_count();
	size_t objects_before = capability_object_count();
	syscall_result_t result;

	result = syscall_dispatch(SYSCALL_CAP_CREATE, foreign->id, pid, object_id, rights, base, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(result.value, 0u);
	result = syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, object_id, rights, restricted, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	result = syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, object_id, rights, unrelated, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(result.value, 4u);
	cr_assert_eq(capability_count(), caps_before);
	cr_assert_eq(capability_object_count(), objects_before);

	result = syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, object_id, rights, base, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cap_id_t derived_id = (cap_id_t)result.value;
	struct capability* derived = cap_acquire(derived_id);
	cr_assert_not_null(derived);
	cr_assert_eq(cap_rights(derived), rights);
	cr_assert_eq(derived->parent->cap_id, base);
	cr_assert_eq(cap_is_authorized(provider_pid, derived), CAP_NOT_AUTHORIZED);
	struct cap_object* object = cap_object_acquire(derived->cap_object_id);
	cr_assert_not_null(object);
	cr_assert_eq(object->endpoint, owned);
	cr_assert_eq(object->object_id, object_id);

	/* Failed publication of a second grant must not unpublish the shared object. */
	caps_before = capability_count();
	objects_before = capability_object_count();
	result =
			syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, object_id, rights, base, invalid_cap_output_pointer());
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(capability_count(), caps_before);
	cr_assert_eq(capability_object_count(), objects_before);
	cr_assert_eq(cap_is_valid(derived), CAP_OK);

	/* Publishing under the very same object is delegation, not derivation. */
	cap_id_t same_parent = cap_create(derived->cap_object_id, pid, CAP_DERIVE, NULL);
	cr_assert_neq(same_parent, CAP_ID_INVALID);
	result = syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, object_id, CAP_WRITE, same_parent, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(result.value, 2u);
	cr_assert(cap_destroy_by_id(same_parent));

	/* A partial revoke cannot alter an independent rights mask. */
	result = syscall_dispatch(SYSCALL_CAP_REVOKE, base, CAP_DERIVE, 0u, 0u, 0u, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(cap_rights(derived), rights);
	result = syscall_dispatch(SYSCALL_CAP_REVOKE, base, 0u, 0u, 0u, 0u, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_null(cap_lookup(derived_id));
	cap_release(derived);
	cap_object_release(object);
	cr_assert(cap_destroy_by_id(restricted));
	cr_assert(cap_destroy_by_id(unrelated));
	cr_assert(cap_object_destroy_with_id(base_object));
	cr_assert_eq(channel_destroy(owned, pid), CHANNEL_OK);
	cr_assert_eq(channel_destroy(foreign, provider_pid), CHANNEL_OK);
	/* The fixture tears down the current process; mark the other test thread too. */
	thread_mark_zombie(&process_main_thread(provider)->thread);
	cr_assert(process_destroy(provider));
	destroy_current_process(process);
}

Test(capability_syscall, derive_accepts_a_kernel_parent) {
	struct process* process = make_current_process("cap/derive-kernel-parent");
	process_id_t pid = process_pid(process);
	struct channel* owned = channel_create(pid, false);
	cr_assert_not_null(owned);
	cap_object_id_t base_object = cap_object_create_kernel(0x2012u, side_effecting_cap_handler, NULL);
	cr_assert_neq(base_object, CAP_OBJECT_ID_INVALID);
	cap_id_t base = cap_create(base_object, pid, CAP_DERIVE | CAP_REVOKE, NULL);
	cr_assert_neq(base, CAP_ID_INVALID);
	syscall_result_t result = syscall_dispatch(SYSCALL_CAP_CREATE, owned->id, pid, 0x2013u, CAP_CALL, base, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cap_id_t derived_id = (cap_id_t)result.value;
	cr_assert_neq(derived_id, CAP_ID_INVALID);
	cr_assert_not_null(cap_lookup(derived_id));
	result = syscall_dispatch(SYSCALL_CAP_REVOKE, base, 0u, 0u, 0u, 0u, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_null(cap_lookup(derived_id));
	cr_assert(cap_object_destroy_with_id(base_object));
	cr_assert_eq(channel_destroy(owned, pid), CHANNEL_OK);
	destroy_current_process(process);
}

Test(capability_syscall, call_validates_response_before_handler_side_effects) {
	struct process* process = make_current_process("cap/call-response-validation");
	cap_object_id_t object_id;
	cap_id_t capability_id;
	struct mapping* request_mapping = NULL;
	struct mapping* response_mapping = NULL;
	void* request_buffer = NULL;
	void* response_buffer = NULL;
	uint32_t response_value = 0u;
	syscall_result_t result;

	cr_assert(test_address_space_map(process_address_space(process),
			TEST_MAPPING_GRANULE,
			MEMORY_ACCESS_READ | MEMORY_ACCESS_WRITE,
			0u,
			TEST_MAPPING_GRANULE,
			0u,
			&request_mapping,
			&request_buffer));
	cr_assert_not_null(request_buffer);
	cr_assert(test_address_space_map(process_address_space(process),
			TEST_MAPPING_GRANULE,
			MEMORY_ACCESS_READ | MEMORY_ACCESS_WRITE,
			0u,
			TEST_MAPPING_GRANULE,
			0u,
			&response_mapping,
			&response_buffer));
	cr_assert_not_null(response_buffer);

	object_id = cap_object_create_kernel(0x2006u, side_effecting_cap_handler, NULL);
	cr_assert_neq(object_id, CAP_OBJECT_ID_INVALID);
	capability_id = cap_create(object_id, process_pid(process), CAP_CALL, NULL);
	cr_assert_neq(capability_id, CAP_ID_INVALID);

	cap_call_side_effect_count = 0u;
	result = syscall_dispatch(SYSCALL_CAP_CALL,
			(uintptr_t)capability_id,
			(uintptr_t)request_buffer,
			1u,
			invalid_cap_output_pointer(),
			sizeof(response_value),
			0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(result.value, 3u, "invalid response buffer should be reported as the response argument");
	cr_assert_eq(cap_call_side_effect_count, 0u, "handler ran before the response buffer was validated");

	result = syscall_dispatch(SYSCALL_CAP_CALL,
			(uintptr_t)capability_id,
			(uintptr_t)request_buffer,
			1u,
			(uintptr_t)response_buffer,
			sizeof(response_value),
			0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_eq(result.value, sizeof(response_value));
	cr_assert_eq(cap_call_side_effect_count, 1u, "valid call should execute the handler exactly once");
	cr_assert_eq(address_space_copy_from(process_address_space(process),
						 (uintptr_t)response_buffer,
						 &response_value,
						 sizeof(response_value)),
			ADDRESS_TRANSFER_OK);
	cr_assert_eq(response_value, 0x12345678u, "validated lazy response buffer did not receive the handler response");

	cr_assert(cap_destroy_by_id(capability_id));
	cr_assert(cap_object_destroy_with_id(object_id));
	cr_assert(address_space_unmap(process_address_space(process), response_mapping));
	cr_assert(address_space_unmap(process_address_space(process), request_mapping));
	mapping_release(response_mapping);
	mapping_release(request_mapping);
	destroy_current_process(process);
}
