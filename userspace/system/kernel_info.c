#include <stddef.h>

#include <base/kernel_info.h>
#include <base/syscall.h>

#include <system/kernel_info.h>
#include <runtime/diagnostic.h>

#include "syscall.h"

syscall_status_t kernel_info_get(struct kernel_info* out_info) {
	syscall_result_t result;

	if (out_info == NULL) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_info);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}

	result = syscall(SYSCALL_KERNEL_INFO, (uintptr_t)out_info, 0u, 0u, 0u, 0u, 0u);
	RUNTIME_DIAGNOSTIC_SYSCALL_RESULT(SYSCALL_KERNEL_INFO, result);
	return result.status;
}
