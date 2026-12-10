#pragma once

#include <base/syscall.h>

/* Copy the kernel's build and architecture identity to userspace. */
syscall_result_t syscall_kernel_info(uintptr_t arg0, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
