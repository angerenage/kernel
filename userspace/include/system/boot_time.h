#pragma once

#include <stdint.h>

#include <base/cap.h>
#include <base/syscall.h>

/* Read the UTC Unix timestamp supplied by the boot environment. */
syscall_status_t boot_time_get(cap_id_t boot_time_cap, int64_t* out_unix_seconds);
