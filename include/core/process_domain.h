#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <core/process.h>

struct id_table;
struct process;
struct process_domain;

typedef uint64_t process_domain_id_t;
#define PROCESS_DOMAIN_ID_INVALID ((process_domain_id_t)0u)

enum process_domain_state {
	PROCESS_DOMAIN_ACTIVE = 0,
	PROCESS_DOMAIN_TERMINATING,
	PROCESS_DOMAIN_TERMINATED,
};

struct process_domain_info {
	process_domain_id_t id;
	process_domain_id_t parent_id;
	enum process_domain_state state;
	size_t process_count;
	size_t child_count;
	/* Includes NEW and EXITING processes in the entire subtree, but not zombies. */
	size_t live_process_count;
};

struct process_domain_process_info {
	process_id_t pid;
	uint64_t trace_id;
	process_domain_id_t domain_id;
};

/* The root is permanent. It is available before the first process is created. */
struct process_domain* process_domain_root(void);

/* Create a child of an active parent and return one owned reference. */
struct process_domain* process_domain_create(struct process_domain* parent);

/* Retain a domain that is already pinned by the caller. */
bool process_domain_retain(struct process_domain* domain);

/* Release a domain reference. The domain may be destroyed if it is empty and has no other references. */
void process_domain_release(struct process_domain* domain);

/* Acquire a direct child by ID, never a sibling or ancestor. */
struct process_domain* process_domain_acquire_child(struct process_domain* parent, process_domain_id_t id);

/* The returned domain is borrowed for the lifetime of the retained process. */
struct process_domain* process_domain_of(const struct process* process);

bool process_domain_get_info(struct process_domain* domain, struct process_domain_info* out);

/* List the direct children of a domain, or all descendants in preorder. */
size_t process_domain_list_children(
		struct process_domain* domain, bool recursive, size_t offset, struct process_domain_info* out, size_t capacity);

/* List the processes in a domain, or all descendants in preorder. */
size_t process_domain_list_processes(struct process_domain* domain, bool recursive, size_t offset,
		struct process_domain_process_info* out, size_t capacity);

/* Close the entire subtree to admission, then request termination of its processes. */
bool process_domain_terminate(struct process_domain* domain, uintptr_t exit_code);

/* Non-consuming wait for termination (not emptiness). Reject waits from inside the subtree. */
bool process_domain_wait(struct process_domain* domain);

/* Register a process in a domain and allocate a PID from the table. */
enum process_result process_domain_register_process(
		struct process_domain* domain, struct process* process, struct id_table* table);

/* Unregister a process from its domain and release table ownership. */
bool process_domain_unregister_process(struct process* process, struct id_table* table);

/* Notify the domain that a process has exited. */
void process_domain_process_exited(struct process* process);
