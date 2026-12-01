#include <libc/string.h>

#include <hal/interrupts.h>
#include <core/address_space.h>
#include <core/cpu.h>
#include <core/interrupt.h>
#include <core/signal.h>
#include <core/user_upcall.h>
#include <core/uthread.h>

#include <criterion/criterion.h>

#include "test_support.h"

static struct cpu interrupt_test_cpu = {.index = 0u, .role = CPU_ROLE_BSP};

extern const struct cpu* hal_interrupt_mock_last_target(void);
extern bool hal_interrupt_mock_unmasked_from_masked(void);
extern size_t hal_interrupt_mock_unmask_count(void);
extern size_t hal_interrupt_mock_mask_count(void);
extern void hal_interrupt_mock_set_mask_failure(bool fail);
extern void hal_interrupt_mock_set_unmask_failure(bool fail);
extern enum hal_interrupt_trigger hal_interrupt_mock_last_trigger(void);
extern enum hal_interrupt_polarity hal_interrupt_mock_last_polarity(void);
extern void hal_interrupt_mock_set_message_ranges(const struct hal_interrupt_message_range* ranges, size_t count);
extern void hal_interrupt_mock_set_message_source_supported(bool supported);
extern bool hal_interrupt_mock_last_message_source(struct hal_interrupt_message_source* out_source);

struct hal_userspace_return_frame {
	bool user;
	uintptr_t entry;
	uintptr_t stack;
	uintptr_t args[USER_UPCALL_ARGUMENT_COUNT];
};

static void interrupt_test_handler(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t arg4) {
	(void)arg0;
	(void)arg1;
	(void)arg2;
	(void)arg3;
	(void)arg4;
}

static void interrupt_test_init_uthread(struct uthread* target, uintptr_t stack_top) {
	ipc_test_init_heap();
	memset(target, 0, sizeof(*target));
	target->process = (struct process*)(uintptr_t)1u;
	target->reference_count = 1u;
	cr_assert(uthread_upcall_state_init(target));
	target->upcall.stack_mapping = (struct mapping*)1u;
	target->upcall.stack_top = stack_top;
}

static struct hal_userspace_return_frame interrupt_test_frame(void) {
	return (struct hal_userspace_return_frame){.user = true, .entry = 0x1000u, .stack = 0x8000u};
}

static struct interrupt* interrupt_test_bind_source(struct signal* signal, uint32_t source_number) {
	interrupt_source_t token;
	struct interrupt* interrupt;

	cr_assert_eq(interrupt_resolve_source(0x10000000u, source_number, &token), INTERRUPT_OK);
	cr_assert_eq(
			interrupt_claim_source(token, INTERRUPT_TRIGGER_LEVEL, INTERRUPT_POLARITY_HIGH, &interrupt), INTERRUPT_OK);
	cr_assert(interrupt_bind(interrupt, signal) == INTERRUPT_OK);
	return interrupt;
}

static struct interrupt* interrupt_test_bind_edge_source(struct signal* signal, uint32_t source_number) {
	interrupt_source_t token;
	struct interrupt* interrupt;

	cr_assert_eq(interrupt_resolve_source(0x10000000u, source_number, &token), INTERRUPT_OK);
	cr_assert_eq(
			interrupt_claim_source(token, INTERRUPT_TRIGGER_EDGE, INTERRUPT_POLARITY_HIGH, &interrupt), INTERRUPT_OK);
	cr_assert_eq(interrupt_bind(interrupt, signal), INTERRUPT_OK);
	return interrupt;
}

Test(interrupt_hal, fixed_sources_start_masked_and_messages_compose) {
	struct hal_interrupt_source source;
	struct hal_interrupt_source_state fixed = {0};
	struct hal_interrupt_delivery delivery;
	struct hal_interrupt_message_range range;
	struct hal_interrupt_message message;
	struct hal_interrupt_source_domain_info fixed_domain;

	cpu_bind_current(&interrupt_test_cpu);
	cr_assert_eq(hal_interrupt_source_domain_count(), 1u);
	cr_assert(hal_interrupt_source_domain_at(0u, &fixed_domain));
	cr_assert_eq(fixed_domain.domain, 0u);
	cr_assert_eq(fixed_domain.source_count, 256u);
	source = (struct hal_interrupt_source){.domain = fixed_domain.domain, .number = 7u};
	struct hal_interrupt_source_info source_info;
	cr_assert(hal_interrupt_source_info(&source, &source_info));
	cr_assert_eq(source_info.delivery.base, source.number);
	cr_assert_eq(source_info.delivery.limit, source.number + 1u);
	cr_assert_eq(source_info.target_kind, HAL_INTERRUPT_TARGET_ROUTABLE);
	cr_assert_null(source_info.fixed_target);
	cr_assert(hal_interrupt_source_target_supported(&source, &interrupt_test_cpu));
	cr_assert_not(hal_interrupt_source_target_supported(&source, NULL));
	delivery = (struct hal_interrupt_delivery){
		.target = &interrupt_test_cpu,
		.event = {.domain = source_info.delivery.domain, .id = source_info.delivery.base},
		.trigger = HAL_INTERRUPT_TRIGGER_FIRMWARE,
		.polarity = HAL_INTERRUPT_POLARITY_FIRMWARE
	};
	cr_assert_not(hal_interrupt_source_mask(&fixed));
	cr_assert_not(hal_interrupt_source_unmask(&fixed));
	cr_assert(hal_interrupt_source_init(&fixed, &source, &delivery));
	cr_assert(fixed.initialized && fixed.masked);
	cr_assert_not(hal_interrupt_source_init(&fixed, &source, &delivery));
	cr_assert(fixed.initialized && fixed.masked);
	cr_assert_eq(fixed.target, &interrupt_test_cpu);
	cr_assert_eq(hal_interrupt_mock_last_target(), &interrupt_test_cpu);
	cr_assert(hal_interrupt_source_unmask(&fixed));
	cr_assert(hal_interrupt_mock_unmasked_from_masked());
	cr_assert_not(fixed.masked);
	cr_assert(hal_interrupt_source_mask(&fixed));
	cr_assert(fixed.masked);
	cr_assert(hal_interrupt_source_unmask(&fixed));
	hal_interrupt_mock_set_mask_failure(true);
	cr_assert_not(hal_interrupt_source_deinit(&fixed));
	cr_assert(fixed.initialized && !fixed.masked);
	hal_interrupt_mock_set_mask_failure(false);
	cr_assert(hal_interrupt_source_deinit(&fixed));
	cr_assert_not(fixed.initialized);
	cr_assert_not(hal_interrupt_source_mask(&fixed));
	cr_assert_not(hal_interrupt_source_unmask(&fixed));
	struct hal_interrupt_source invalid_source = {.domain = fixed_domain.domain + 1u, .number = source.number};
	cr_assert_not(hal_interrupt_source_init(&fixed, &invalid_source, &delivery));
	cr_assert_not(fixed.initialized);
	delivery.event.id = fixed_domain.source_count;
	cr_assert_not(hal_interrupt_source_init(&fixed, &source, &delivery));
	cr_assert_not(fixed.initialized);
	delivery.event.id = source.number;
	cr_assert_eq(hal_interrupt_message_range_count(), 1u);
	cr_assert(hal_interrupt_message_range_at(0u, &range));
	cr_assert(range.delivery.base <= 64u && range.delivery.limit > 64u);
	struct hal_interrupt_message_request request = {
		.domain = range.domain, .target = &interrupt_test_cpu, .event = {.domain = range.delivery.domain, .id = 64u}
	};
	cr_assert(hal_interrupt_message_target_supported(request.domain, request.source, request.target));
	cr_assert_not(hal_interrupt_message_target_supported(request.domain, request.source, NULL));
	struct hal_interrupt_message_state message_state = {0};
	cr_assert(hal_interrupt_message_init(&message_state, &request, &message));
	cr_assert_eq(message.address, 0xfee00000u);
	cr_assert_eq(message.data, 64u);
	cr_assert_not(hal_interrupt_message_init(&message_state, &request, &message));
	cr_assert(hal_interrupt_message_deinit(&message_state));
	struct hal_interrupt_message_source producer = {.domain = 0u, .id = 1u};
	request.source = &producer;
	cr_assert_not(hal_interrupt_message_target_supported(request.domain, request.source, request.target));
	cr_assert_not(hal_interrupt_message_init(&message_state, &request, &message));
	request.source = NULL;
	request.domain++;
	cr_assert_not(hal_interrupt_message_init(&message_state, &request, &message));
	cr_assert(hal_interrupt_message_deinit(&message_state));
}

Test(interrupt_core, message_allocation_tries_every_matching_range) {
	const struct hal_interrupt_message_range ranges[] = {
		{.domain = 0u, .delivery = {.domain = 0u, .base = 10u, .limit = 12u}},
		{.domain = 1u, .delivery = {.domain = 1u, .base = 0u, .limit = 1u}},
		{.domain = 0u, .delivery = {.domain = 0u, .base = 20u, .limit = 22u}},
	};
	struct interrupt* interrupts[3] = {0};
	struct interrupt_message messages[3];
	interrupt_message_context_t context;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	cr_assert(interrupt_message_context_create(0u, NULL, &context));
	hal_interrupt_mock_set_message_ranges(ranges, sizeof(ranges) / sizeof(ranges[0]));
	for (size_t index = 0u; index < 3u; index++) {
		enum interrupt_result result = interrupt_allocate_message(context, &interrupts[index], &messages[index]);
		cr_assert_eq(result, INTERRUPT_OK, "allocation %zu failed with %d", index, (int)result);
	}
	cr_assert_eq(messages[0].message_data, 10u);
	cr_assert_eq(messages[1].message_data, 11u);
	cr_assert_eq(messages[2].message_data, 20u);
	for (size_t index = 0u; index < 3u; index++) {
		cr_assert_eq(interrupt_destroy(interrupts[index]), INTERRUPT_OK);
		interrupt_release(interrupts[index]);
	}

	hal_interrupt_mock_set_message_ranges(NULL, 0u);
	struct interrupt* unused_interrupt = NULL;
	struct interrupt_message unused_message;
	cr_assert_eq(interrupt_allocate_message(context, &unused_interrupt, &unused_message), INTERRUPT_NOT_FOUND);
	const struct hal_interrupt_message_range default_range = {
		.domain = 0u, .delivery = {.domain = 0u, .base = 0u, .limit = 256u}
	};
	hal_interrupt_mock_set_message_ranges(&default_range, 1u);

	const struct hal_interrupt_message_source producer = {.domain = 0u, .id = 37u};
	struct hal_interrupt_message_source decoded;
	hal_interrupt_mock_set_message_source_supported(true);
	cr_assert(interrupt_message_context_create(0u, &producer, &context));
	cr_assert_eq(interrupt_allocate_message(context, &unused_interrupt, &unused_message), INTERRUPT_OK);
	cr_assert(hal_interrupt_mock_last_message_source(&decoded));
	cr_assert_eq(decoded.domain, producer.domain);
	cr_assert_eq(decoded.id, producer.id);
	cr_assert_eq(interrupt_destroy(unused_interrupt), INTERRUPT_OK);
	interrupt_release(unused_interrupt);
	hal_interrupt_mock_set_message_source_supported(false);
	cr_assert_not(interrupt_message_context_create(1u, &producer, &context));
	cr_assert_not(interrupt_message_context_create(UINT32_MAX, NULL, &context));
}

Test(interrupt_core, message_events_reuse_only_after_explicit_quiescence) {
	const struct hal_interrupt_message_range range = {
		.domain = 0u, .delivery = {.domain = 0u, .base = 230u, .limit = 231u}
	};
	interrupt_message_context_t context;
	struct interrupt_message first_message;
	struct interrupt_message second_message;
	struct interrupt* first;
	struct interrupt* second;
	struct interrupt* unavailable = NULL;
	struct signal* signal;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	cr_assert(interrupt_message_context_create(0u, NULL, &context));
	hal_interrupt_mock_set_message_ranges(&range, 1u);
	cr_assert_eq(interrupt_allocate_message(context, &first, &first_message), INTERRUPT_OK);
	signal = signal_create();
	cr_assert_not_null(signal);
	cr_assert_eq(interrupt_bind(first, signal), INTERRUPT_OK);
	cr_assert_eq(interrupt_quiesce_message(first), INTERRUPT_UNAVAILABLE);
	cr_assert_eq(interrupt_unbind(first), INTERRUPT_OK);
	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_quiesce_message(first), INTERRUPT_OK);
	cr_assert_eq(interrupt_quiesce_message(first), INTERRUPT_OK);
	cr_assert_eq(interrupt_destroy(first), INTERRUPT_OK);
	interrupt_release(first);

	cr_assert_eq(interrupt_allocate_message(context, &second, &second_message), INTERRUPT_OK);
	cr_assert_eq(second_message.message_data, first_message.message_data);
	cr_assert_eq(interrupt_destroy(second), INTERRUPT_OK);
	interrupt_release(second);
	cr_assert_eq(interrupt_allocate_message(context, &unavailable, &second_message), INTERRUPT_UNAVAILABLE);
}

Test(interrupt_core, source_identity_configuration_and_signal_lifecycle) {
	interrupt_source_t token;
	struct interrupt* interrupt;
	struct interrupt_info info;
	struct signal* signal;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	cr_assert_eq(interrupt_resolve_source(0x10000000u, 7u, &token), INTERRUPT_OK);
	cr_assert_neq(token, INTERRUPT_SOURCE_INVALID);
	cr_assert_eq(
			interrupt_claim_source(token, INTERRUPT_TRIGGER_LEVEL, INTERRUPT_POLARITY_LOW, &interrupt), INTERRUPT_OK);
	cr_assert_eq(hal_interrupt_mock_last_trigger(), HAL_INTERRUPT_TRIGGER_LEVEL);
	cr_assert_eq(hal_interrupt_mock_last_polarity(), HAL_INTERRUPT_POLARITY_LOW);

	signal = signal_create();
	cr_assert_not_null(signal);
	cr_assert_eq(interrupt_bind(interrupt, signal), INTERRUPT_OK);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 7u}));
	cr_assert(signal_has_value(signal));

	hal_interrupt_mock_set_unmask_failure(true);
	interrupt_signal_ready(signal_id(signal));
	hal_interrupt_mock_set_unmask_failure(false);
	interrupt_signal_ready(signal_id(signal));
	cr_assert(hal_interrupt_mock_unmasked_from_masked());

	hal_interrupt_mock_set_mask_failure(true);
	cr_assert_eq(signal_destroy(signal), SIGNAL_UNAVAILABLE);
	cr_assert_eq(interrupt_get_info(interrupt, &info), INTERRUPT_OK);
	cr_assert(info.bound);
	hal_interrupt_mock_set_mask_failure(false);
	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_get_info(interrupt, &info), INTERRUPT_OK);
	cr_assert_not(info.bound);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
}

Test(interrupt_core, level_mask_failure_quarantines_dispatch_route) {
	struct signal* signal;
	struct interrupt* interrupt;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt = interrupt_test_bind_source(signal, 19u);

	hal_interrupt_mock_set_mask_failure(true);
	cr_assert_not(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 19u}));
	cr_assert_not(signal_has_value(signal));
	cr_assert_not(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 19u}));
	hal_interrupt_mock_set_mask_failure(false);

	cr_assert_eq(interrupt_unbind(interrupt), INTERRUPT_OK);
	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
}

Test(interrupt_core, late_signal_destroy_rollback_restores_interrupt_binding) {
	struct interrupt_info info;
	struct interrupt* interrupt;
	struct signal* signal;
	signal_id_t id;
	size_t unmask_count;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	id = signal_id(signal);
	interrupt = interrupt_test_bind_source(signal, 8u);
	unmask_count = hal_interrupt_mock_unmask_count();

	signal->id = SIGNAL_ID_INVALID;
	hal_interrupt_mock_set_unmask_failure(true);
	cr_assert_eq(signal_destroy(signal), SIGNAL_NOT_FOUND);
	cr_assert_eq(interrupt_get_info(interrupt, &info), INTERRUPT_OK);
	cr_assert(info.bound);
	cr_assert_not(signal->closing);

	signal->id = id;
	hal_interrupt_mock_set_unmask_failure(false);
	interrupt_signal_ready(id);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count + 1u);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 8u}));
	cr_assert(signal_has_value(signal));

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_get_info(interrupt, &info), INTERRUPT_OK);
	cr_assert_not(info.bound);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
}

/* Edge IRQs stay unmasked while userspace handles the previous event. A second
 * edge is remembered and delivered once the first interrupt upcall completes. */
Test(interrupt_core, edge_sources_remain_unmasked_and_retrigger) {
	struct signal* signal;
	struct interrupt* interrupt;
	struct uthread target;
	struct hal_userspace_return_frame frame = interrupt_test_frame();
	size_t unmask_count;
	size_t mask_count;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt_test_init_uthread(&target, 0x9000u);
	cr_assert_eq(signal_register_handler(signal, &target, interrupt_test_handler, SIGNAL_HANDLER_FLAG_NONE), SIGNAL_OK);
	interrupt = interrupt_test_bind_edge_source(signal, 16u);
	unmask_count = hal_interrupt_mock_unmask_count();
	mask_count = hal_interrupt_mock_mask_count();

	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 16u}));
	cr_assert_not_null(target.upcall.pending);
	cr_assert_eq(target.upcall.count, 1u);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 16u}));
	cr_assert_eq(target.upcall.count, 1u);
	cr_assert_eq(hal_interrupt_mock_mask_count(), mask_count);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);

	cr_assert_eq(uthread_upcall_deliver(&target, &frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&target, &frame), USER_UPCALL_OK);
	cr_assert_eq(target.upcall.count, 1u);
	cr_assert_eq(hal_interrupt_mock_mask_count(), mask_count);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);
	cr_assert_eq(uthread_upcall_deliver(&target, &frame), USER_UPCALL_DEFERRED);
	cr_assert_eq(uthread_upcall_deliver(&target, &frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&target, &frame), USER_UPCALL_OK);
	cr_assert_eq(target.upcall.count, 0u);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
	cr_assert_eq(__atomic_load_n(&target.reference_count, __ATOMIC_ACQUIRE), 1u);
	uthread_upcall_state_deinit(&target);
}

Test(interrupt_core, interrupt_upcalls_form_a_completion_barrier) {
	struct signal* signal;
	struct interrupt* interrupt;
	struct uthread persistent;
	struct uthread oneshot;
	struct hal_userspace_return_frame persistent_frame = interrupt_test_frame();
	struct hal_userspace_return_frame oneshot_frame = interrupt_test_frame();
	size_t unmask_count;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt_test_init_uthread(&persistent, 0x9000u);
	interrupt_test_init_uthread(&oneshot, 0xa000u);
	cr_assert_eq(
			signal_register_handler(signal, &persistent, interrupt_test_handler, SIGNAL_HANDLER_FLAG_NONE), SIGNAL_OK);
	cr_assert_eq(
			signal_register_handler(signal, &oneshot, interrupt_test_handler, SIGNAL_HANDLER_FLAG_ONESHOT), SIGNAL_OK);
	interrupt = interrupt_test_bind_source(signal, 11u);
	unmask_count = hal_interrupt_mock_unmask_count();

	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 11u}));
	cr_assert_eq(persistent.upcall.pending[persistent.upcall.head].origin, USER_UPCALL_ORIGIN_INTERRUPT_SIGNAL);
	cr_assert((persistent.upcall.pending[persistent.upcall.head].flags & USER_UPCALL_FLAG_INTERRUPT_REARM) != 0u);
	cr_assert_eq(oneshot.upcall.pending[oneshot.upcall.head].origin, USER_UPCALL_ORIGIN_INTERRUPT_SIGNAL);
	cr_assert((oneshot.upcall.pending[oneshot.upcall.head].flags & USER_UPCALL_FLAG_INTERRUPT_REARM) == 0u);

	cr_assert_eq(uthread_upcall_deliver(&persistent, &persistent_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&persistent, &persistent_frame), USER_UPCALL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);
	cr_assert_eq(uthread_upcall_deliver(&oneshot, &oneshot_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&oneshot, &oneshot_frame), USER_UPCALL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count + 1u);

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
	cr_assert_eq(__atomic_load_n(&persistent.reference_count, __ATOMIC_ACQUIRE), 1u);
	cr_assert_eq(__atomic_load_n(&oneshot.reference_count, __ATOMIC_ACQUIRE), 1u);
	uthread_upcall_state_deinit(&persistent);
	uthread_upcall_state_deinit(&oneshot);
}

Test(interrupt_core, late_completion_uses_retained_signal_after_id_reuse) {
	struct signal* old_signal;
	struct signal* replacement;
	struct interrupt* old_interrupt;
	struct interrupt* replacement_interrupt;
	struct uthread old_target;
	struct uthread replacement_target;
	struct hal_userspace_return_frame old_frame = interrupt_test_frame();
	struct hal_userspace_return_frame replacement_frame = interrupt_test_frame();
	signal_id_t reused_id;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	old_signal = signal_create();
	cr_assert_not_null(old_signal);
	reused_id = signal_id(old_signal);
	interrupt_test_init_uthread(&old_target, 0x9000u);
	cr_assert_eq(signal_register_handler(old_signal, &old_target, interrupt_test_handler, SIGNAL_HANDLER_FLAG_ONESHOT),
			SIGNAL_OK);
	old_interrupt = interrupt_test_bind_source(old_signal, 17u);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 17u}));
	cr_assert_eq(old_target.upcall.count, 1u);
	cr_assert_eq(old_signal->interrupt_upcalls_outstanding, 1u);

	cr_assert_eq(signal_destroy(old_signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(old_interrupt), INTERRUPT_OK);
	interrupt_release(old_interrupt);

	replacement = signal_create();
	cr_assert_not_null(replacement);
	cr_assert_eq(signal_id(replacement), reused_id, "the regression must reuse the removed Signal ID");
	cr_assert_neq(old_target.upcall.pending[old_target.upcall.head].completion_signal,
			replacement,
			"the old request must retain its original Signal instance");
	interrupt_test_init_uthread(&replacement_target, 0xa000u);
	cr_assert_eq(
			signal_register_handler(replacement, &replacement_target, interrupt_test_handler, SIGNAL_HANDLER_FLAG_NONE),
			SIGNAL_OK);
	replacement_interrupt = interrupt_test_bind_source(replacement, 18u);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 18u}));
	cr_assert_eq(replacement->interrupt_upcalls_outstanding, 1u);

	cr_assert_eq(uthread_upcall_deliver(&old_target, &old_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&old_target, &old_frame), USER_UPCALL_OK);
	cr_assert_eq(replacement->interrupt_upcalls_outstanding,
			1u,
			"late completion from the old Signal must not change replacement accounting");

	cr_assert_eq(uthread_upcall_deliver(&replacement_target, &replacement_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&replacement_target, &replacement_frame), USER_UPCALL_OK);
	cr_assert_eq(replacement->interrupt_upcalls_outstanding, 0u);
	cr_assert_eq(signal_destroy(replacement), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(replacement_interrupt), INTERRUPT_OK);
	interrupt_release(replacement_interrupt);
	uthread_upcall_state_deinit(&old_target);
	uthread_upcall_state_deinit(&replacement_target);
}

Test(interrupt_core, oneshot_and_ordinary_upcalls_do_not_request_rearm) {
	struct signal* signal;
	struct interrupt* interrupt;
	struct uthread ordinary;
	struct uthread oneshot;
	struct hal_userspace_return_frame ordinary_frame = interrupt_test_frame();
	struct hal_userspace_return_frame oneshot_frame = interrupt_test_frame();
	struct signal_payload payload = {0};
	size_t unmask_count;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt_test_init_uthread(&ordinary, 0x9000u);
	interrupt_test_init_uthread(&oneshot, 0xa000u);
	cr_assert_eq(
			signal_register_handler(signal, &ordinary, interrupt_test_handler, SIGNAL_HANDLER_FLAG_NONE), SIGNAL_OK);
	interrupt = interrupt_test_bind_source(signal, 12u);
	unmask_count = hal_interrupt_mock_unmask_count();

	cr_assert_eq(signal_send(signal, 42u, &payload, NULL, NULL), SIGNAL_OK);
	cr_assert_eq(ordinary.upcall.pending[ordinary.upcall.head].origin, USER_UPCALL_ORIGIN_SIGNAL);
	cr_assert_eq(uthread_upcall_deliver(&ordinary, &ordinary_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&ordinary, &ordinary_frame), USER_UPCALL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);
	cr_assert_eq(signal_unregister_handler(signal, &ordinary), SIGNAL_OK);

	cr_assert_eq(
			signal_register_handler(signal, &oneshot, interrupt_test_handler, SIGNAL_HANDLER_FLAG_ONESHOT), SIGNAL_OK);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 12u}));
	cr_assert_eq(uthread_upcall_deliver(&oneshot, &oneshot_frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&oneshot, &oneshot_frame), USER_UPCALL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
	cr_assert_eq(__atomic_load_n(&ordinary.reference_count, __ATOMIC_ACQUIRE), 1u);
	cr_assert_eq(__atomic_load_n(&oneshot.reference_count, __ATOMIC_ACQUIRE), 1u);
	uthread_upcall_state_deinit(&ordinary);
	uthread_upcall_state_deinit(&oneshot);
}

Test(interrupt_core, registering_handler_rearms_after_oneshot_completion) {
	struct signal* signal;
	struct interrupt* interrupt;
	struct uthread oneshot;
	struct hal_userspace_return_frame frame = interrupt_test_frame();
	size_t unmask_count;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt_test_init_uthread(&oneshot, 0x9000u);
	cr_assert_eq(
			signal_register_handler(signal, &oneshot, interrupt_test_handler, SIGNAL_HANDLER_FLAG_ONESHOT), SIGNAL_OK);
	interrupt = interrupt_test_bind_source(signal, 13u);
	unmask_count = hal_interrupt_mock_unmask_count();

	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 13u}));
	cr_assert_eq(uthread_upcall_deliver(&oneshot, &frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&oneshot, &frame), USER_UPCALL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count);

	cr_assert_eq(
			signal_register_handler(signal, &oneshot, interrupt_test_handler, SIGNAL_HANDLER_FLAG_ONESHOT), SIGNAL_OK);
	cr_assert_eq(hal_interrupt_mock_unmask_count(), unmask_count + 1u);
	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 13u}));
	cr_assert_eq(oneshot.upcall.count, 1u);
	cr_assert_eq(oneshot.upcall.pending[oneshot.upcall.head].origin, USER_UPCALL_ORIGIN_INTERRUPT_SIGNAL);
	cr_assert_eq(uthread_upcall_deliver(&oneshot, &frame), USER_UPCALL_DEFERRED);
	cr_assert_eq(uthread_upcall_deliver(&oneshot, &frame), USER_UPCALL_OK);
	cr_assert_eq(uthread_upcall_restore(&oneshot, &frame), USER_UPCALL_OK);

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
	cr_assert_eq(__atomic_load_n(&oneshot.reference_count, __ATOMIC_ACQUIRE), 1u);
	uthread_upcall_state_deinit(&oneshot);
}

Test(interrupt_core, signal_refusal_is_not_reported_as_already_bound) {
	struct signal* signal;
	struct interrupt* interrupt;
	struct uthread target;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	signal = signal_create();
	cr_assert_not_null(signal);
	interrupt_test_init_uthread(&target, 0x9000u);
	cr_assert_eq(signal_register_handler(signal, &target, interrupt_test_handler, SIGNAL_HANDLER_FLAG_NONE), SIGNAL_OK);
	interrupt = interrupt_test_bind_source(signal, 14u);

	cr_assert(interrupt_handle_event((struct hal_interrupt_event){.domain = 0u, .id = 14u}));
	cr_assert_eq(interrupt_unbind(interrupt), INTERRUPT_OK);
	cr_assert_eq(interrupt_bind(interrupt, signal), INTERRUPT_UNAVAILABLE);
	cr_assert_eq(signal_unregister_handler(signal, &target), SIGNAL_OK);
	cr_assert_eq(interrupt_bind(interrupt, signal), INTERRUPT_OK);

	cr_assert_eq(signal_destroy(signal), SIGNAL_OK);
	cr_assert_eq(interrupt_destroy(interrupt), INTERRUPT_OK);
	interrupt_release(interrupt);
	cr_assert_eq(__atomic_load_n(&target.reference_count, __ATOMIC_ACQUIRE), 1u);
	uthread_upcall_state_deinit(&target);
}

Test(interrupt_core, routing_table_retains_published_interrupts) {
	interrupt_message_context_t context;
	struct interrupt_message message;
	interrupt_source_t token;
	struct interrupt* source_interrupt;
	struct interrupt* message_interrupt;
	struct interrupt_info info;

	cpu_bind_current(&interrupt_test_cpu);
	ipc_test_init_heap();
	cr_assert(interrupt_init());
	cr_assert_eq(interrupt_resolve_source(0x10000000u, 15u, &token), INTERRUPT_OK);
	cr_assert_eq(interrupt_claim_source(token, INTERRUPT_TRIGGER_EDGE, INTERRUPT_POLARITY_HIGH, &source_interrupt),
			INTERRUPT_OK);
	interrupt_release(source_interrupt);
	cr_assert(interrupt_retain(source_interrupt));
	cr_assert_eq(interrupt_get_info(source_interrupt, &info), INTERRUPT_OK);
	cr_assert_eq(interrupt_destroy(source_interrupt), INTERRUPT_OK);
	interrupt_release(source_interrupt);

	cr_assert(interrupt_message_context_create(0u, NULL, &context));
	cr_assert_eq(interrupt_allocate_message(context, &message_interrupt, &message), INTERRUPT_OK);
	interrupt_release(message_interrupt);
	cr_assert(interrupt_retain(message_interrupt));
	cr_assert_eq(interrupt_get_info(message_interrupt, &info), INTERRUPT_OK);
	cr_assert_eq(interrupt_destroy(message_interrupt), INTERRUPT_OK);
	interrupt_release(message_interrupt);
}
