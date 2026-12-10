#include "system.h"

#include <libc/string.h>
#include <stdbool.h>
#include <stdint.h>

#include <base/kernel_info.h>
#include <core/syscall.h>

#include "kernel_config.h"

extern const uint8_t __kernel_build_id_note_start[] __attribute__((weak));
extern const uint8_t __kernel_build_id_note_end[] __attribute__((weak));

enum {
	ELF_NOTE_HEADER_SIZE = 12u,
	ELF_NOTE_GNU_BUILD_ID = 3u,
	KERNEL_BUILD_ID_SIZE = 20u,
};

static const char* kernel_machine_name(void) {
#if defined(PLATFORM_PC_X86_64)
	return "x86_64";
#elif defined(PLATFORM_PC_AARCH64)
	return "aarch64";
#elif defined(PLATFORM_PC_RISCV64)
	return "riscv64";
#elif defined(PLATFORM_PC_LOONGARCH64)
	return "loongarch64";
#else
	return "unknown";
#endif
}

static uint32_t read_u32(const uint8_t* bytes) {
	uint32_t value;

	memcpy(&value, bytes, sizeof(value));
	return value;
}

/* Extract the linker-generated GNU SHA-1 build ID without exposing ELF details to userspace. */
static bool kernel_build_id(uint8_t output[KERNEL_BUILD_ID_SIZE]) {
	uintptr_t start = (uintptr_t)__kernel_build_id_note_start;
	uintptr_t end = (uintptr_t)__kernel_build_id_note_end;
	const uint8_t* bytes;
	size_t cursor = 0u;
	size_t note_size;

	if (start == 0u || end <= start) return false;
	bytes = (const uint8_t*)start;
	note_size = (size_t)(end - start);
	while (note_size - cursor >= ELF_NOTE_HEADER_SIZE) {
		uint32_t name_length = read_u32(bytes + cursor);
		uint32_t description_length = read_u32(bytes + cursor + 4u);
		uint32_t type = read_u32(bytes + cursor + 8u);
		size_t aligned_name_length;
		size_t aligned_description_length;

		cursor += ELF_NOTE_HEADER_SIZE;
		if (name_length > UINT32_MAX - 3u || description_length > UINT32_MAX - 3u) return false;
		aligned_name_length = ((size_t)name_length + 3u) & ~(size_t)3u;
		aligned_description_length = ((size_t)description_length + 3u) & ~(size_t)3u;
		if (aligned_name_length > note_size - cursor ||
				aligned_description_length > note_size - cursor - aligned_name_length)
			return false;
		if (name_length == 4u && description_length == KERNEL_BUILD_ID_SIZE && type == ELF_NOTE_GNU_BUILD_ID &&
				memcmp(bytes + cursor, "GNU\0", 4u) == 0) {
			memcpy(output, bytes + cursor + aligned_name_length, KERNEL_BUILD_ID_SIZE);
			return true;
		}
		cursor += aligned_name_length + aligned_description_length;
	}
	return false;
}

static void format_build_id(char output[KERNEL_INFO_BUILD_ID_MAX]) {
	static const char hex[] = "0123456789abcdef";
	uint8_t build_id[KERNEL_BUILD_ID_SIZE];

	if (!kernel_build_id(build_id)) {
		strlcpy(output, "unknown", KERNEL_INFO_BUILD_ID_MAX);
		return;
	}
	for (size_t index = 0u; index < KERNEL_BUILD_ID_SIZE; index++) {
		output[2u * index] = hex[build_id[index] >> 4u];
		output[2u * index + 1u] = hex[build_id[index] & 0x0fu];
	}
	output[2u * KERNEL_BUILD_ID_SIZE] = '\0';
}

syscall_result_t syscall_kernel_info(
		uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t arg4, uintptr_t arg5) {
	struct kernel_info info = {0};

	(void)arg1;
	(void)arg2;
	(void)arg3;
	(void)arg4;
	(void)arg5;

	strlcpy(info.system_name, "Liestra", sizeof(info.system_name));
	strlcpy(info.release, KERNEL_RELEASE, sizeof(info.release));
	format_build_id(info.build_id);
	strlcpy(info.git_commit, KERNEL_GIT_COMMIT, sizeof(info.git_commit));
	strlcpy(info.build_date, KERNEL_BUILD_DATE, sizeof(info.build_date));
	strlcpy(info.machine, kernel_machine_name(), sizeof(info.machine));
	return syscall_copy_to_user(syscall_current_user_space(), arg0, &info, sizeof(info), 0u);
}
