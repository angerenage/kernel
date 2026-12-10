#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <base/cap.h>
#include <base/kernel_info.h>

#include <system/kernel_info.h>

enum uname_field {
	UNAME_FIELD_SYSTEM = 1u << 0u,
	UNAME_FIELD_RELEASE = 1u << 1u,
	UNAME_FIELD_VERSION = 1u << 2u,
	UNAME_FIELD_MACHINE = 1u << 3u,
	UNAME_FIELD_GIT_COMMIT = 1u << 4u,
	UNAME_FIELD_ALL = UNAME_FIELD_SYSTEM | UNAME_FIELD_RELEASE | UNAME_FIELD_VERSION | UNAME_FIELD_MACHINE |
			UNAME_FIELD_GIT_COMMIT,
};

static void print_usage(void) {
	(void)printf("Usage: uname [-asrvmg] [--help]\n"
				 "Print kernel identity supplied directly by the kernel.\n"
				 "  -a  print all available fields\n"
				 "  -s  print system name (default)\n"
				 "  -r  print kernel release\n"
				 "  -v  print linker-generated build hash and UTC build date\n"
				 "  -m  print machine architecture\n"
				 "  -g  print source Git commit\n");
}

static bool select_option(char option, unsigned* fields) {
	if (fields == NULL) return false;
	switch (option) {
	case 'a':
		*fields = UNAME_FIELD_ALL;
		return true;
	case 's':
		*fields |= UNAME_FIELD_SYSTEM;
		return true;
	case 'r':
		*fields |= UNAME_FIELD_RELEASE;
		return true;
	case 'v':
		*fields |= UNAME_FIELD_VERSION;
		return true;
	case 'm':
		*fields |= UNAME_FIELD_MACHINE;
		return true;
	case 'g':
		*fields |= UNAME_FIELD_GIT_COMMIT;
		return true;
	default:
		return false;
	}
}

static int print_field(const char* value, bool* first) {
	if (value == NULL || first == NULL) return 1;
	if (!*first && printf(" ") < 0) return 1;
	if (printf("%s", value) < 0) return 1;
	*first = false;
	return 0;
}

/* The version field intentionally contains both immutable build identity and build time. */
static int print_version(const struct kernel_info* info, bool* first) {
	if (info == NULL || first == NULL) return 1;
	if (!*first && printf(" ") < 0) return 1;
	if (printf("%s %s", info->build_id, info->build_date) < 0) return 1;
	*first = false;
	return 0;
}

int main(int argc, char** argv, size_t capc, const cap_id_t* capv) {
	struct kernel_info info;
	unsigned fields = 0u;
	bool first = true;

	/* Program arguments exclude the executable name in this userspace ABI. */
	if (argc < 0 || (argc != 0 && argv == NULL) || capc != 0u || capv != NULL) return 1;
	for (int index = 0; index < argc; index++) {
		const char* argument = argv[index];
		if (argument == NULL) return 1;
		if (strcmp(argument, "--help") == 0) {
			print_usage();
			return 0;
		}
		if (argument[0] != '-' || argument[1] == '\0') {
			print_usage();
			return 1;
		}
		for (size_t position = 1u; argument[position] != '\0'; position++) {
			if (!select_option(argument[position], &fields)) {
				print_usage();
				return 1;
			}
		}
	}

	if (fields == 0u) fields = UNAME_FIELD_SYSTEM;
	if (kernel_info_get(&info) != SYSCALL_STATUS_OK) {
		(void)printf("uname: kernel information unavailable\n");
		return 1;
	}
	if (((fields & UNAME_FIELD_SYSTEM) != 0u && print_field(info.system_name, &first) != 0) ||
			((fields & UNAME_FIELD_RELEASE) != 0u && print_field(info.release, &first) != 0) ||
			((fields & UNAME_FIELD_VERSION) != 0u && print_version(&info, &first) != 0) ||
			((fields & UNAME_FIELD_MACHINE) != 0u && print_field(info.machine, &first) != 0) ||
			((fields & UNAME_FIELD_GIT_COMMIT) != 0u && print_field(info.git_commit, &first) != 0) || printf("\n") < 0)
		return 1;
	return 0;
}
