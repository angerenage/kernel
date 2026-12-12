#pragma once

#include <base/process_domain.h>
#include <base/syscall.h>

/* Read info about a process domain through its capability. */
syscall_status_t process_domain_get_info(cap_id_t cap, struct process_domain_info* out);

/* List child domains through a domain capability. */
syscall_status_t process_domain_list_children(cap_id_t cap, bool recursive, size_t offset,
		struct process_domain_info* out, size_t capacity, size_t* returned);

/* List processes within a domain. */
syscall_status_t process_domain_list_processes(cap_id_t cap, bool recursive, size_t offset,
		struct process_domain_process_info* out, size_t capacity, size_t* returned);

/* Create a new process domain. */
syscall_status_t process_domain_create(cap_id_t parent, cap_id_t* out_cap);

/* Acquire a child process domain. */
syscall_status_t process_domain_acquire_child(
		cap_id_t parent, process_domain_id_t id, cap_rights_t rights, cap_id_t* out_cap);

/* Terminate a process domain. */
syscall_status_t process_domain_terminate(cap_id_t cap, uintptr_t exit_code);

/* Wait for a process domain to terminate. */
syscall_status_t process_domain_wait(cap_id_t cap);
