#pragma once

/*
 * Convenience helpers for discovering and using program loader services.
 *
 * These helpers are intentionally separate from the loader protocol itself.
 * They use init's service registry, cache the selected loader advertisement,
 * delegate file capabilities to its provider and perform the loader protocol
 * calls on behalf of the caller.
 */

#include <stddef.h>

#include <base/cap.h>
#include <base/syscall.h>

#define PROGRAM_LOADER_NAMESPACE "exec"

struct program_load_result {
	cap_id_t load_cap;
	process_id_t process_id;
};

struct program_run_result {
	cap_id_t process_cap;
	cap_id_t thread_cap;
};

struct program_capability_argument {
	cap_id_t capability;
	cap_rights_t rights;
};

/* Prepare a program in the calling process's own domain. */
syscall_status_t program_load(const char* service, cap_id_t file_cap, const char* name, size_t name_size,
		struct program_load_result* out_result);

/* Prepare a program in an explicitly selected domain. The caller retains domain_cap and file_cap. */
syscall_status_t program_load_in_domain(const char* service, cap_id_t domain_cap, cap_id_t file_cap, const char* name,
		size_t name_size, struct program_load_result* out_result);

/* Delegate ordered capability arguments, start a loading object and receive process control. */
syscall_status_t program_run(const struct program_load_result* load, size_t argc, const char* const argv[], size_t capc,
		const struct program_capability_argument capv[], struct program_run_result* out_result);

/* Abandon a loading object returned by program_load() without starting it. */
syscall_status_t program_cancel(cap_id_t load_cap);
