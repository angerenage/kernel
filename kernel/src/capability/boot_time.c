#include "boot_time.h"

#include <string.h>

#include <base/boot_time.h>
#include <base/cap.h>
#include <base/kernel_resource.h>
#include <base/syscall.h>
#include <boot/info.h>
#include <core/capability.h>
#include <kernel/capability.h>

static cap_object_id_t boot_time_object_id = CAP_OBJECT_ID_INVALID;

static syscall_result_t boot_time_handler(const struct cap_request* request) {
	struct boot_time_request input;
	struct boot_time_response output;
	const struct boot_info* info;

	if ((request->rights & (CAP_CALL | CAP_READ)) != (CAP_CALL | CAP_READ) || request->request == NULL ||
			request->request_size != sizeof(input) || !cap_kernel_response_fits(request, sizeof(output)))
		return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);

	memcpy(&input, request->request, sizeof(input));
	if (input.op != BOOT_TIME_OP_GET) return syscall_result_error(SYSCALL_STATUS_BAD_ARGUMENT, 0u);

	info = boot_info_get();
	if (info == NULL || !info->boot_time_available) return syscall_result_error(SYSCALL_STATUS_UNAVAILABLE, 0u);
	output.unix_seconds = info->boot_time_unix_seconds;
	return cap_kernel_write_response(request, &output, sizeof(output));
}

bool kernel_capability_boot_time_init(void) {
	boot_time_object_id = cap_object_create_kernel(KERNEL_RESOURCE_TYPE_BOOT_TIME, boot_time_handler, NULL);
	return boot_time_object_id != CAP_OBJECT_ID_INVALID;
}

bool kernel_capability_boot_time_available(void) {
	return boot_time_object_id != CAP_OBJECT_ID_INVALID;
}

cap_id_t kernel_capability_boot_time_grant(process_id_t recipient) {
	if (!kernel_capability_boot_time_available()) return CAP_ID_INVALID;
	return cap_create(boot_time_object_id, recipient, CAP_CALL | CAP_READ | CAP_DELEGATE, NULL);
}
