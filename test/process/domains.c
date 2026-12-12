#include <core/process_domain.h>

#include "test_support.h"

Test(process, domain_hierarchy_and_membership) {
	struct process_domain* root = process_domain_root();
	struct process_domain* parent;
	struct process_domain* child;
	struct process_domain* sibling;
	struct process_domain* acquired;
	struct process_domain_info info;
	struct process_domain_info domains[4];
	struct process_domain_process_info processes[4];
	struct process* first = NULL;
	struct process* second = NULL;
	struct process* outside = NULL;

	init_process_test_environment();
	parent = process_domain_create(root);
	sibling = process_domain_create(root);
	cr_assert_not_null(parent);
	cr_assert_not_null(sibling);
	child = process_domain_create(parent);
	cr_assert_not_null(child);
	cr_assert_eq(process_create(&first, "first", parent), PROCESS_OK);
	cr_assert_eq(process_create(&second, "second", child), PROCESS_OK);
	cr_assert_eq(process_create(&outside, "outside", sibling), PROCESS_OK);
	cr_assert_eq(process_domain_of(first), parent);
	cr_assert_eq(process_domain_of(second), child);
	cr_assert_eq(process_domain_of(outside), sibling);
	cr_assert(process_domain_get_info(parent, &info));
	cr_assert_eq(info.process_count, 1u);
	cr_assert_eq(info.child_count, 1u);
	cr_assert_eq(info.live_process_count, 2u);
	cr_assert_eq(process_domain_list_children(parent, false, 0u, domains, 4u), 1u);
	cr_assert_eq(domains[0].parent_id, info.id);
	acquired = process_domain_acquire_child(parent, domains[0].id);
	cr_assert_eq(acquired, child);
	process_domain_release(acquired);
	cr_assert_null(process_domain_acquire_child(child, info.id));
	cr_assert_eq(process_domain_list_processes(parent, false, 0u, processes, 4u), 1u);
	cr_assert_eq(processes[0].pid, process_pid(first));
	cr_assert_eq(process_domain_list_processes(parent, true, 0u, processes, 4u), 2u);
	cr_assert_eq(processes[0].pid, process_pid(first));
	cr_assert_eq(processes[1].pid, process_pid(second));
	cr_assert_eq(process_domain_list_processes(parent, true, 1u, processes, 1u), 1u);
	cr_assert_eq(processes[0].pid, process_pid(second));

	cr_assert(process_destroy(first));
	cr_assert(process_destroy(second));
	cr_assert(process_destroy(outside));
	process_domain_release(child);
	process_domain_release(parent);
	process_domain_release(sibling);
}

Test(process, domain_snapshots_traverse_preorder_and_honor_pagination) {
	struct process_domain* parent;
	struct process_domain* first;
	struct process_domain* second;
	struct process_domain* grandchild;
	struct process_domain_info info;
	struct process_domain_info children[3];
	struct process_domain_process_info processes[3];
	process_domain_id_t first_id;
	process_domain_id_t second_id;
	process_domain_id_t grandchild_id;
	struct process* first_process = NULL;
	struct process* second_process = NULL;
	struct process* grandchild_process = NULL;

	init_process_test_environment();
	parent = process_domain_create(process_domain_root());
	cr_assert_not_null(parent);
	first = process_domain_create(parent);
	second = process_domain_create(parent);
	cr_assert_not_null(first);
	cr_assert_not_null(second);
	grandchild = process_domain_create(first);
	cr_assert_not_null(grandchild);
	cr_assert(process_domain_get_info(first, &info));
	first_id = info.id;
	cr_assert(process_domain_get_info(second, &info));
	second_id = info.id;
	cr_assert(process_domain_get_info(grandchild, &info));
	grandchild_id = info.id;

	/* Children are prepended; recursive snapshots are preorder traversals. */
	cr_assert_eq(process_domain_list_children(parent, false, 0u, children, 3u), 2u);
	cr_assert_eq(children[0].id, second_id);
	cr_assert_eq(children[1].id, first_id);
	cr_assert_eq(process_domain_list_children(parent, true, 0u, children, 3u), 3u);
	cr_assert_eq(children[0].id, second_id);
	cr_assert_eq(children[1].id, first_id);
	cr_assert_eq(children[2].id, grandchild_id);
	cr_assert_eq(process_domain_list_children(parent, true, 1u, children, 1u), 1u);
	cr_assert_eq(children[0].id, first_id);
	cr_assert_eq(process_domain_list_children(parent, true, 0u, NULL, 0u), 0u);

	cr_assert_eq(process_create(&first_process, "first", first), PROCESS_OK);
	cr_assert_eq(process_create(&second_process, "second", second), PROCESS_OK);
	cr_assert_eq(process_create(&grandchild_process, "grandchild", grandchild), PROCESS_OK);
	cr_assert_eq(process_domain_list_processes(parent, true, 0u, processes, 3u), 3u);
	cr_assert_eq(processes[0].pid, process_pid(second_process));
	cr_assert_eq(processes[0].domain_id, second_id);
	cr_assert_eq(processes[1].pid, process_pid(first_process));
	cr_assert_eq(processes[1].domain_id, first_id);
	cr_assert_eq(processes[2].pid, process_pid(grandchild_process));
	cr_assert_eq(processes[2].domain_id, grandchild_id);
	cr_assert_eq(process_domain_list_processes(parent, true, 2u, processes, 1u), 1u);
	cr_assert_eq(processes[0].pid, process_pid(grandchild_process));
	cr_assert_eq(process_domain_list_processes(parent, false, 0u, NULL, 0u), 0u);

	cr_assert(process_destroy(first_process));
	cr_assert(process_destroy(second_process));
	cr_assert(process_destroy(grandchild_process));
	process_domain_release(grandchild);
	process_domain_release(first);
	process_domain_release(second);
	process_domain_release(parent);
}

Test(process, domain_lifetime_is_independent_of_creator_and_members) {
	struct process_domain* root = process_domain_root();
	struct process_domain* parent;
	struct process_domain* child;
	struct process_domain* acquired;
	struct process_domain_info info;
	process_domain_id_t parent_id;
	process_domain_id_t child_id;
	struct process* process = NULL;
	struct process* held;

	init_process_test_environment();
	parent = process_domain_create(root);
	cr_assert_not_null(parent);
	child = process_domain_create(parent);
	cr_assert_not_null(child);
	cr_assert(process_domain_get_info(parent, &info));
	parent_id = info.id;
	cr_assert(process_domain_get_info(child, &info));
	child_id = info.id;
	cr_assert_eq(process_create(&process, "member", child), PROCESS_OK);
	process_domain_release(parent);
	process_domain_release(child);

	/* Parent survives by structural membership; child survives by process ownership. */
	acquired = process_domain_acquire_child(root, parent_id);
	cr_assert_not_null(acquired);
	child = process_domain_acquire_child(acquired, child_id);
	cr_assert_not_null(child);
	process_domain_release(acquired);
	process_domain_release(child);

	held = process_acquire(process_pid(process));
	cr_assert_eq(held, process);
	cr_assert(process_destroy(process));
	cr_assert(process_domain_get_info(process_domain_of(held), &info));
	cr_assert_eq(info.process_count, 0u);
	cr_assert_eq(info.state, PROCESS_DOMAIN_ACTIVE);
	process_release(held);
	cr_assert_null(process_domain_acquire_child(root, parent_id));
}

Test(process, domain_recursive_termination_waits_for_execution_not_reaping) {
	struct process_domain* root = process_domain_root();
	struct process_domain* parent;
	struct process_domain* child;
	struct process_domain* sibling;
	struct process_domain_info info;
	struct process* prepared = NULL;
	struct process* running = NULL;
	struct process* outside = NULL;
	struct process* rejected = NULL;
	struct uthread* thread = NULL;

	init_process_test_environment();
	parent = process_domain_create(root);
	sibling = process_domain_create(root);
	cr_assert_not_null(parent);
	cr_assert_not_null(sibling);
	child = process_domain_create(parent);
	cr_assert_not_null(child);
	cr_assert_eq(process_create(&prepared, "prepared", parent), PROCESS_OK);
	cr_assert_eq(process_create(&running, "running", child), PROCESS_OK);
	cr_assert_eq(process_create(&outside, "outside", sibling), PROCESS_OK);
	cr_assert_eq(process_start_main_thread(running,
						 &thread,
						 &(const struct process_thread_params){.name = "running", .user_entry = 0x400000u}),
			PROCESS_THREAD_SPAWN_OK);
	cr_assert_not_null(thread);

	cr_assert(process_domain_terminate(parent, 123u));
	cr_assert_eq(process_get_state(prepared), PROCESS_STATE_ZOMBIE);
	cr_assert_eq(process_get_state(running), PROCESS_STATE_EXITING);
	cr_assert(thread_cancel_requested(&thread->thread));
	cr_assert_eq(process_get_state(outside), PROCESS_STATE_NEW);
	cr_assert(process_domain_get_info(parent, &info));
	cr_assert_eq(info.state, PROCESS_DOMAIN_TERMINATING);
	cr_assert_eq(info.live_process_count, 1u);
	cr_assert_null(process_domain_create(child));
	cr_assert_eq(process_create(&rejected, "rejected", child), PROCESS_DOMAIN_CLOSED);
	cr_assert_null(rejected);

	thread_mark_zombie(&thread->thread);
	process_notify_thread_exit(running, &thread->thread, 123u);
	cr_assert(process_domain_get_info(parent, &info));
	cr_assert_eq(info.state, PROCESS_DOMAIN_TERMINATED);
	cr_assert_eq(info.live_process_count, 0u);
	cr_assert_eq(info.process_count, 1u);
	cr_assert(process_domain_get_info(child, &info));
	cr_assert_eq(info.state, PROCESS_DOMAIN_TERMINATED);
	cr_assert_eq(info.process_count, 1u);
	cr_assert(process_domain_wait(parent));
	cr_assert(process_domain_wait(parent));
	cr_assert(process_domain_terminate(parent, 456u));
	cr_assert_eq(prepared->exit_code, 123u);
	cr_assert_eq(running->exit_code, 123u);

	cr_assert(process_destroy(prepared));
	cr_assert(process_destroy(running));
	cr_assert(process_destroy(outside));
	process_domain_release(child);
	process_domain_release(parent);
	process_domain_release(sibling);
}

Test(process, empty_domain_remains_active_until_terminated_or_released) {
	struct process_domain* root = process_domain_root();
	struct process_domain* domain;
	struct process_domain_info info;
	process_domain_id_t id;
	struct process* process = NULL;

	init_process_test_environment();
	domain = process_domain_create(root);
	cr_assert_not_null(domain);
	cr_assert_eq(process_create(&process, "member", domain), PROCESS_OK);
	cr_assert(process_destroy(process));
	cr_assert(process_domain_get_info(domain, &info));
	cr_assert_eq(info.state, PROCESS_DOMAIN_ACTIVE);
	cr_assert_eq(info.process_count, 0u);
	cr_assert_eq(info.live_process_count, 0u);
	id = info.id;
	cr_assert(process_domain_terminate(domain, 0u));
	cr_assert(process_domain_wait(domain));
	cr_assert_null(process_domain_create(domain));
	process_domain_release(domain);
	cr_assert_null(process_domain_acquire_child(root, id));
}

Test(process, domain_termination_from_member_defers_its_own_exit) {
	struct process_domain* domain;
	struct process* self = NULL;
	struct process* other = NULL;
	struct process* inherited = NULL;
	struct uthread* thread = NULL;

	init_process_test_environment();
	domain = process_domain_create(process_domain_root());
	cr_assert_not_null(domain);
	cr_assert_eq(process_create(&self, "self", domain), PROCESS_OK);
	cr_assert_eq(process_create(&other, "other", domain), PROCESS_OK);
	cr_assert_eq(process_start_main_thread(
						 self, &thread, &(const struct process_thread_params){.name = "self", .user_entry = 0x400000u}),
			PROCESS_THREAD_SPAWN_OK);
	cr_assert(sched_remove_runnable(&thread->thread));
	sched_set_current(cpu_current(), &thread->thread);
	cr_assert_eq(process_create(&inherited, "inherited", process_domain_of(process_current())), PROCESS_OK);
	cr_assert_eq(process_domain_of(inherited), domain);
	cr_assert(!process_domain_wait(domain));
	cr_assert(process_domain_terminate(domain, 42u));
	cr_assert(thread_cancel_requested(&thread->thread));
	cr_assert_eq(process_get_state(other), PROCESS_STATE_ZOMBIE);
	cr_assert_eq(process_get_state(inherited), PROCESS_STATE_ZOMBIE);

	sched_set_current(cpu_current(), sched_idle_thread(cpu_current()));
	thread_mark_zombie(&thread->thread);
	process_notify_thread_exit(self, &thread->thread, 42u);
	cr_assert(process_domain_wait(domain));
	cr_assert(process_destroy(self));
	cr_assert(process_destroy(other));
	cr_assert(process_destroy(inherited));
	process_domain_release(domain);
}
