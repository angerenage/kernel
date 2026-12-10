#pragma once

/* Fixed-size strings make the direct kernel-information syscall ABI bounded. */
enum {
	KERNEL_INFO_SYSTEM_NAME_MAX = 32u,
	KERNEL_INFO_RELEASE_MAX = 32u,
	KERNEL_INFO_BUILD_ID_MAX = 41u,
	KERNEL_INFO_GIT_COMMIT_MAX = 41u,
	KERNEL_INFO_BUILD_DATE_MAX = 32u,
	KERNEL_INFO_MACHINE_MAX = 32u,
};

struct kernel_info {
	char system_name[KERNEL_INFO_SYSTEM_NAME_MAX];
	char release[KERNEL_INFO_RELEASE_MAX];
	char build_id[KERNEL_INFO_BUILD_ID_MAX];
	char git_commit[KERNEL_INFO_GIT_COMMIT_MAX];
	char build_date[KERNEL_INFO_BUILD_DATE_MAX];
	char machine[KERNEL_INFO_MACHINE_MAX];
};
