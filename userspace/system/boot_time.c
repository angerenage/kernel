#include <stdint.h>

#include <base/boot_time.h>

#include <system/boot_time.h>
#include <system/capability.h>
#include <runtime/diagnostic.h>

syscall_status_t boot_time_get(cap_id_t boot_time_cap, int64_t* out_unix_seconds) {
	const struct boot_time_request request = {.op = BOOT_TIME_OP_GET};
	struct boot_time_response response;
	syscall_result_t result;

	if (boot_time_cap == CAP_ID_INVALID) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(boot_time_cap);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}
	if (out_unix_seconds == NULL) {
		RUNTIME_DIAGNOSTIC_INVALID_PARAMETER(out_unix_seconds);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}

	result = cap_call_syscall(boot_time_cap, &request, sizeof(request), &response, sizeof(response));
	RUNTIME_DIAGNOSTIC_OPERATION_RESULT(BOOT_TIME_OP_GET, result);
	if (result.status != SYSCALL_STATUS_OK) return result.status;
	if (result.value != sizeof(response)) {
		RUNTIME_DIAGNOSTIC_INVALID_STATE("BOOT_TIME_OP_GET returned an invalid response");
		return SYSCALL_STATUS_FAILED;
	}
	*out_unix_seconds = response.unix_seconds;
	return SYSCALL_STATUS_OK;
}
