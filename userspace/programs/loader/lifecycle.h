#pragma once

#include <base/channel.h>
#include <base/syscall.h>

#include <protocol/loader.h>

#include "load.h"

/* Unpublish a terminal load regardless of its current grants or calls. */
syscall_status_t loader_unpublish_terminal(channel_id_t endpoint, struct loader_loaded_program* program);

/* Unpublish an abandoned load only while it remains unused. */
bool loader_unpublish_abandoned(channel_id_t endpoint, struct loader_loaded_program* program);

/* Enter the consuming RUN phase before invoking the process operation. */
syscall_status_t loader_run_process(
		struct loader_loaded_program* program, const void* startup, size_t startup_size, cap_id_t* out_thread_cap);

/* Revoke caller grants prepared for a RUN result that cannot be published. */
void loader_revoke_run_response(struct loader_v1_run_response* response);

/* Release loader state after ownership of a running process transfers. */
void loader_release_program(struct loader_loaded_program* program);
