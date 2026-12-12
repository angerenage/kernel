#pragma once

#include <stddef.h>
#include <stdint.h>

#include <base/cap.h>
#include <base/loader.h>
#include <base/syscall.h>

/* Load an ELF boot module into a new process in the selected domain. */
syscall_status_t loader_load(
		cap_id_t loader_cap, cap_id_t module_cap, cap_id_t domain_cap, struct loader_load_response* out_response);
