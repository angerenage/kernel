#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <base/cap.h>

#include <system/memory.h>
#include <runtime/heap.h>

enum free_unit {
	FREE_UNIT_BYTES,
	FREE_UNIT_KIBI,
	FREE_UNIT_MEBI,
	FREE_UNIT_GIBI,
	FREE_UNIT_TEBI,
	FREE_UNIT_PEBI,
	FREE_UNIT_KILO,
	FREE_UNIT_MEGA,
	FREE_UNIT_GIGA,
	FREE_UNIT_TERA,
	FREE_UNIT_PETA,
};

struct free_options {
	enum free_unit unit;
	bool human;
	bool si;
	bool line;
};

enum {
	FREE_VALUE_CAPACITY = 32u,
	FREE_COLUMN_WIDTH = 15u,
};

static void print_usage(void) {
	(void)printf("Usage: free [OPTION]...\n"
				 "Show memory capacity and use within this program's allocator environment.\n"
				 "\n"
				 "  -b, --bytes   show bytes (the default)\n"
				 "  -k, --kibi    show kibibytes\n"
				 "  -m, --mebi    show mebibytes\n"
				 "  -g, --gibi    show gibibytes\n"
				 "      --tebi    show tebibytes\n"
				 "      --pebi    show pebibytes\n"
				 "      --kilo    show kilobytes\n"
				 "      --mega    show megabytes\n"
				 "      --giga    show gigabytes\n"
				 "      --tera    show terabytes\n"
				 "      --peta    show petabytes\n"
				 "  -h, --human   show human-readable values\n"
				 "      --si      use decimal units with --human\n"
				 "  -L, --line    print one key=value line\n"
				 "      --help    display this help and exit\n"
				 "\n"
				 "All reported capacity is scoped to this program's allocator environment.\n"
				 "Used is committed memory and free is estimated additional capacity.\n"
				 "External memory pressure may reduce free without increasing used.\n");
}

static bool unit_divisor(enum free_unit unit, size_t* out_divisor) {
	static const size_t binary_divisors[] = {
		1ull,
		1024ull,
		1024ull * 1024ull,
		1024ull * 1024ull * 1024ull,
		1024ull * 1024ull * 1024ull * 1024ull,
		1024ull * 1024ull * 1024ull * 1024ull * 1024ull,
	};
	static const size_t decimal_divisors[] = {
		1000ull,
		1000ull * 1000ull,
		1000ull * 1000ull * 1000ull,
		1000ull * 1000ull * 1000ull * 1000ull,
		1000ull * 1000ull * 1000ull * 1000ull * 1000ull,
	};

	if (out_divisor == NULL) return false;
	if (unit >= FREE_UNIT_BYTES && unit <= FREE_UNIT_PEBI) {
		*out_divisor = binary_divisors[unit];
		return true;
	}
	if (unit >= FREE_UNIT_KILO && unit <= FREE_UNIT_PETA) {
		*out_divisor = decimal_divisors[unit - FREE_UNIT_KILO];
		return true;
	}
	return false;
}

static bool format_scaled(size_t value, enum free_unit unit, char* output, size_t output_size) {
	size_t divisor;
	int result;

	if (output == NULL || output_size == 0u || !unit_divisor(unit, &divisor)) return false;
	result = snprintf(output, output_size, "%zu", value / divisor);
	return result >= 0 && (size_t)result < output_size;
}

static bool format_human(size_t value, bool si, char* output, size_t output_size) {
	static const char* const binary_names[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
	static const char* const decimal_names[] = {"B", "KB", "MB", "GB", "TB", "PB"};
	size_t divisor = 1u;
	size_t base = si ? 1000u : 1024u;
	const char* const* names = si ? decimal_names : binary_names;
	size_t index = 0u;
	size_t whole;
	size_t fraction;
	int result;

	while (index + 1u < sizeof(binary_names) / sizeof(binary_names[0]) && value / divisor >= base) {
		divisor *= base;
		index++;
	}
	whole = value / divisor;

	if (index == 0u) result = snprintf(output, output_size, "%zu%s", whole, names[index]);
	else {
		fraction = ((value % divisor) * 10u) / divisor;
		result = snprintf(output, output_size, "%zu.%zu%s", whole, fraction, names[index]);
	}
	return result >= 0 && (size_t)result < output_size;
}

static bool select_long_option(const char* argument, struct free_options* options) {
	if (argument == NULL || options == NULL) return false;
	if (strcmp(argument, "--bytes") == 0) options->unit = FREE_UNIT_BYTES;
	else if (strcmp(argument, "--kibi") == 0) options->unit = FREE_UNIT_KIBI;
	else if (strcmp(argument, "--mebi") == 0) options->unit = FREE_UNIT_MEBI;
	else if (strcmp(argument, "--gibi") == 0) options->unit = FREE_UNIT_GIBI;
	else if (strcmp(argument, "--tebi") == 0) options->unit = FREE_UNIT_TEBI;
	else if (strcmp(argument, "--pebi") == 0) options->unit = FREE_UNIT_PEBI;
	else if (strcmp(argument, "--kilo") == 0) options->unit = FREE_UNIT_KILO;
	else if (strcmp(argument, "--mega") == 0) options->unit = FREE_UNIT_MEGA;
	else if (strcmp(argument, "--giga") == 0) options->unit = FREE_UNIT_GIGA;
	else if (strcmp(argument, "--tera") == 0) options->unit = FREE_UNIT_TERA;
	else if (strcmp(argument, "--peta") == 0) options->unit = FREE_UNIT_PETA;
	else if (strcmp(argument, "--human") == 0) options->human = true;
	else if (strcmp(argument, "--si") == 0) options->si = true;
	else if (strcmp(argument, "--line") == 0) options->line = true;
	else return false;
	return true;
}

static bool select_short_options(const char* argument, struct free_options* options) {
	if (argument == NULL || options == NULL || argument[0] != '-' || argument[1] == '\0') return false;
	for (size_t index = 1u; argument[index] != '\0'; index++) {
		switch (argument[index]) {
		case 'b':
			options->unit = FREE_UNIT_BYTES;
			break;
		case 'k':
			options->unit = FREE_UNIT_KIBI;
			break;
		case 'm':
			options->unit = FREE_UNIT_MEBI;
			break;
		case 'g':
			options->unit = FREE_UNIT_GIBI;
			break;
		case 'h':
			options->human = true;
			break;
		case 'L':
			options->line = true;
			break;
		default:
			return false;
		}
	}
	return true;
}

static int print_stats(const struct memory_allocator_stats* stats, const struct free_options* options) {
	char total[FREE_VALUE_CAPACITY];
	char used[FREE_VALUE_CAPACITY];
	char materialized[FREE_VALUE_CAPACITY];
	char free[FREE_VALUE_CAPACITY];
	size_t ignored_divisor;

	if (stats == NULL || options == NULL) return 1;
	if (options->human) {
		if (!format_human(stats->quota_bytes, options->si, total, sizeof(total)) ||
				!format_human(stats->allocated_bytes, options->si, used, sizeof(used)) ||
				!format_human(stats->materialized_bytes, options->si, materialized, sizeof(materialized)) ||
				!format_human(stats->available_bytes, options->si, free, sizeof(free)))
			return 1;
	}
	else if (!unit_divisor(options->unit, &ignored_divisor) ||
			 !format_scaled(stats->quota_bytes, options->unit, total, sizeof(total)) ||
			 !format_scaled(stats->allocated_bytes, options->unit, used, sizeof(used)) ||
			 !format_scaled(stats->materialized_bytes, options->unit, materialized, sizeof(materialized)) ||
			 !format_scaled(stats->available_bytes, options->unit, free, sizeof(free)))
		return 1;
	if (options->line)
		return printf("total=%s used=%s materialized=%s free=%s\n", total, used, materialized, free) < 0 ? 1 : 0;
	return printf("%-*s %*s %*s %*s %*s\n"
				  "%-*s %*s %*s %*s %*s\n",
				   FREE_COLUMN_WIDTH,
				   "",
				   FREE_COLUMN_WIDTH,
				   "total",
				   FREE_COLUMN_WIDTH,
				   "used",
				   FREE_COLUMN_WIDTH,
				   "materialized",
				   FREE_COLUMN_WIDTH,
				   "free",
				   FREE_COLUMN_WIDTH,
				   "memory",
				   FREE_COLUMN_WIDTH,
				   total,
				   FREE_COLUMN_WIDTH,
				   used,
				   FREE_COLUMN_WIDTH,
				   materialized,
				   FREE_COLUMN_WIDTH,
				   free) < 0
				   ? 1
				   : 0;
}

int main(int argc, char** argv, size_t capc, const cap_id_t* capv) {
	struct memory_allocator_stats stats;
	struct free_options options = {.unit = FREE_UNIT_BYTES};

	if (argc < 0 || (argc != 0 && argv == NULL) || capc != 0u || capv != NULL) return 1;
	for (int index = 0; index < argc; index++) {
		if (argv[index] == NULL) return 1;
		if (strcmp(argv[index], "--help") == 0) {
			if (argc == 1) {
				print_usage();
				return 0;
			}
			(void)fprintf(stderr, "free: --help cannot be combined with other options\n");
			return 1;
		}
		if ((argv[index][0] == '-' && argv[index][1] == '-' && !select_long_option(argv[index], &options)) ||
				(argv[index][0] == '-' && argv[index][1] != '-' && !select_short_options(argv[index], &options))) {
			(void)fprintf(stderr, "free: unrecognized option: %s\n", argv[index]);
			return 1;
		}
		if (argv[index][0] != '-') {
			(void)fprintf(stderr, "free: unexpected argument: %s\n", argv[index]);
			return 1;
		}
	}
	if (memory_allocator_stats(runtime_heap_memory_allocator_cap, &stats) != SYSCALL_STATUS_OK) {
		(void)fprintf(stderr, "free: memory statistics unavailable\n");
		return 1;
	}
	return print_stats(&stats, &options);
}
