#pragma once

#include <stdbool.h>

#include <base/process.h>

#include <runtime/registry.h>

#include "init.h"

/* Start and supervise the foundational services and managers. */
int supervisor_run(struct init_state* init, cap_id_t registry_process_cap);
