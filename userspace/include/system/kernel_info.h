#pragma once

#include <base/kernel_info.h>
#include <base/syscall.h>

/* Read the kernel's system name, release, build ID, Git commit, build date, and machine architecture. */
syscall_status_t kernel_info_get(struct kernel_info* out_info);
