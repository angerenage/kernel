#include <string.h>

#include <base/kernel_info.h>

#include "test_support.h"

Test(syscall, kernel_info_returns_build_identity) {
	struct kernel_info info;
	syscall_result_t result;

	memset(&info, 0, sizeof(info));
	result = syscall_dispatch(SYSCALL_KERNEL_INFO, (uintptr_t)&info, 0u, 0u, 0u, 0u, 0u);
	cr_assert_eq(result.status, SYSCALL_STATUS_OK);
	cr_assert_str_eq(info.system_name, "Liestra");
	cr_assert_neq(info.release[0], '\0');
	cr_assert_neq(info.build_id[0], '\0');
	cr_assert_neq(info.git_commit[0], '\0');
	cr_assert_neq(info.build_date[0], '\0');
	cr_assert_neq(info.machine[0], '\0');
}

Test(syscall, kernel_info_rejects_a_null_output) {
	const syscall_result_t result = syscall_dispatch(SYSCALL_KERNEL_INFO, 0u, 0u, 0u, 0u, 0u, 0u);

	cr_assert_eq(result.status, SYSCALL_STATUS_BAD_ARGUMENT);
	cr_assert_eq(result.value, 0u);
}
