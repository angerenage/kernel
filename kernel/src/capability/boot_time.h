#pragma once

#include <stdbool.h>

#include <base/cap.h>
#include <base/process.h>

/* Initialize the boot-time capability. */
bool kernel_capability_boot_time_init(void);

/* Check whether the boot-time capability is available. */
bool kernel_capability_boot_time_available(void);

/* Grant the boot-time capability to a process. */
cap_id_t kernel_capability_boot_time_grant(process_id_t recipient);
