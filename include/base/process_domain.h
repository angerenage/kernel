#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/cap.h>
#include <base/process.h>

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

#define PROCESS_DOMAIN_SELF_RIGHTS ((cap_rights_t)(CAP_CALL | CAP_EXEC | CAP_DELEGATE))
#define PROCESS_DOMAIN_FULL_RIGHTS                                                                                     \
	((cap_rights_t)(CAP_CALL | CAP_READ | CAP_EXEC | CAP_ALLOCATE | CAP_MANAGE | CAP_DESTROY | CAP_WAIT |              \
					CAP_DELEGATE | CAP_REVOKE))

enum process_domain_op {
	PROCESS_DOMAIN_OP_INFO = 0,
	PROCESS_DOMAIN_OP_LIST_PROCESSES,
	PROCESS_DOMAIN_OP_LIST_CHILDREN,
	PROCESS_DOMAIN_OP_CREATE_PROCESS,
	PROCESS_DOMAIN_OP_CREATE_CHILD,
	PROCESS_DOMAIN_OP_ACQUIRE_CHILD,
	PROCESS_DOMAIN_OP_TERMINATE,
	PROCESS_DOMAIN_OP_WAIT,
};

struct process_domain_request_header {
	enum process_domain_op op;
};

/* The response is an array of the corresponding info records, with no trailing header.
 * The result byte count determines the number returned. Pagination is not a stable snapshot. */
struct process_domain_list_request {
	struct process_domain_request_header header;
	uint32_t recursive;
	size_t offset;
	size_t capacity;
};

/* Name includes the final NUL byte and is copied inline (no caller pointers). */
struct process_domain_create_process_request {
	struct process_domain_request_header header;
	uint32_t name_size;
	char name[];
};

struct process_domain_acquire_child_request {
	struct process_domain_request_header header;
	process_domain_id_t id;
	cap_rights_t rights;
};

struct process_domain_cap_response {
	cap_id_t capability;
};

struct process_domain_terminate_request {
	struct process_domain_request_header header;
	uintptr_t exit_code;
};
