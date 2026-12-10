#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <base/cap.h>

#include <runtime/time.h>

enum {
	NANOSECONDS_PER_SECOND = 1000000000ull,
	NANOSECONDS_PER_MICROSECOND = 1000u,
	SECONDS_PER_MINUTE = 60u,
	SECONDS_PER_HOUR = 60u * SECONDS_PER_MINUTE,
	SECONDS_PER_DAY = 24u * SECONDS_PER_HOUR,
};

enum uptime_output {
	UPTIME_OUTPUT_NORMAL,
	UPTIME_OUTPUT_PRETTY,
	UPTIME_OUTPUT_RAW,
	UPTIME_OUTPUT_SINCE,
};

static void print_usage(void) {
	(void)printf("Usage: uptime [--pretty | --raw | --since]\n"
				 "Show elapsed monotonic time since boot.\n"
				 "  --pretty  show a human-readable duration\n"
				 "  --raw     show decimal seconds with microsecond precision\n"
				 "  --since   show the UTC time at which the system booted\n");
}

static int print_normal(uint64_t seconds) {
	uint64_t days = seconds / SECONDS_PER_DAY;

	seconds %= SECONDS_PER_DAY;
	return printf("up %llud %02llu:%02llu:%02llu\n",
				   (unsigned long long)days,
				   (unsigned long long)(seconds / SECONDS_PER_HOUR),
				   (unsigned long long)((seconds % SECONDS_PER_HOUR) / SECONDS_PER_MINUTE),
				   (unsigned long long)(seconds % SECONDS_PER_MINUTE)) < 0
				   ? 1
				   : 0;
}

static int print_pretty(uint64_t seconds) {
	uint64_t days = seconds / SECONDS_PER_DAY;
	uint64_t hours;
	uint64_t minutes;
	uint64_t remaining_seconds;
	int written;

	seconds %= SECONDS_PER_DAY;
	hours = seconds / SECONDS_PER_HOUR;
	minutes = (seconds % SECONDS_PER_HOUR) / SECONDS_PER_MINUTE;
	remaining_seconds = seconds % SECONDS_PER_MINUTE;
	if (days != 0u) {
		written = printf("up %llu day%s", (unsigned long long)days, days == 1u ? "" : "s");
		if (written < 0) return 1;
		if (hours != 0u) {
			written = printf(", %llu hour%s", (unsigned long long)hours, hours == 1u ? "" : "s");
			if (written < 0) return 1;
		}
	}
	else if (hours != 0u) {
		written = printf("up %llu hour%s", (unsigned long long)hours, hours == 1u ? "" : "s");
		if (written < 0) return 1;
	}
	else {
		written = printf("up");
		if (written < 0) return 1;
	}
	written = printf("%s %llu minute%s",
			days != 0u || hours != 0u ? "," : "",
			(unsigned long long)minutes,
			minutes == 1u ? "" : "s");
	if (written < 0) return 1;
	return printf(", %llu second%s\n", (unsigned long long)remaining_seconds, remaining_seconds == 1u ? "" : "s") < 0
				   ? 1
				   : 0;
}

static void civil_from_days(int64_t days, int64_t* out_year, uint64_t* out_month, uint64_t* out_day) {
	int64_t era;
	uint64_t day_of_era;
	uint64_t year_of_era;
	uint64_t day_of_year;
	uint64_t month_prime;
	int64_t year;

	/* The civil date algorithm uses a March-based year and day zero at 1970-01-01. */
	days += 719468;
	era = (days >= 0 ? days : days - 146096) / 146097;
	day_of_era = (uint64_t)(days - era * 146097);
	year_of_era = (day_of_era - day_of_era / 1460u + day_of_era / 36524u - day_of_era / 146096u) / 365u;
	year = (int64_t)year_of_era + era * 400;
	day_of_year = day_of_era - (365u * year_of_era + year_of_era / 4u - year_of_era / 100u);
	month_prime = (5u * day_of_year + 2u) / 153u;
	*out_day = day_of_year - (153u * month_prime + 2u) / 5u + 1u;
	*out_month = month_prime < 10u ? month_prime + 3u : month_prime - 9u;
	*out_year = year + (*out_month <= 2u ? 1 : 0);
}

static int print_since(int64_t unix_seconds, const char* timezone) {
	int64_t days = unix_seconds / (int64_t)SECONDS_PER_DAY;
	int64_t day_seconds = unix_seconds % (int64_t)SECONDS_PER_DAY;
	int64_t year;
	uint64_t month;
	uint64_t day;

	if (day_seconds < 0) {
		days--;
		day_seconds += SECONDS_PER_DAY;
	}
	civil_from_days(days, &year, &month, &day);
	return printf("%04lld-%02llu-%02llu %02llu:%02llu:%02llu %s\n",
				   (long long)year,
				   (unsigned long long)month,
				   (unsigned long long)day,
				   (unsigned long long)(day_seconds / (int64_t)SECONDS_PER_HOUR),
				   (unsigned long long)((day_seconds % (int64_t)SECONDS_PER_HOUR) / (int64_t)SECONDS_PER_MINUTE),
				   (unsigned long long)(day_seconds % (int64_t)SECONDS_PER_MINUTE),
				   timezone) < 0
				   ? 1
				   : 0;
}

int main(int argc, char** argv, size_t capc, const cap_id_t* capv) {
	uint64_t nanoseconds;
	uint64_t seconds;
	struct runtime_time time;
	enum uptime_output output = UPTIME_OUTPUT_NORMAL;

	if (argc < 0 || (argc != 0 && argv == NULL) || capc != 0u || capv != NULL) return 1;
	for (int index = 0; index < argc; index++) {
		if (strcmp(argv[index], "--help") == 0) {
			if (argc == 1) {
				print_usage();
				return 0;
			}
			(void)fprintf(stderr, "uptime: --help cannot be combined with other options\n");
			return 1;
		}
		if (strcmp(argv[index], "--pretty") == 0) {
			if (output != UPTIME_OUTPUT_NORMAL) goto conflicting_options;
			output = UPTIME_OUTPUT_PRETTY;
			continue;
		}
		if (strcmp(argv[index], "--raw") == 0) {
			if (output != UPTIME_OUTPUT_NORMAL) goto conflicting_options;
			output = UPTIME_OUTPUT_RAW;
			continue;
		}
		if (strcmp(argv[index], "--since") == 0) {
			if (output != UPTIME_OUTPUT_NORMAL) goto conflicting_options;
			output = UPTIME_OUTPUT_SINCE;
			continue;
		}
		if (argv[index][0] == '-') (void)fprintf(stderr, "uptime: unrecognized option: %s\n", argv[index]);
		else (void)fprintf(stderr, "uptime: unexpected argument: %s\n", argv[index]);
		return 1;
	}
	if (!runtime_time_get(&time)) {
		(void)fprintf(stderr, "uptime: time service unavailable\n");
		return 1;
	}
	if (output == UPTIME_OUTPUT_SINCE) return print_since(time.boot_local_seconds, time.timezone);
	nanoseconds = time.monotonic_nanoseconds;

	seconds = nanoseconds / NANOSECONDS_PER_SECOND;
	if (output == UPTIME_OUTPUT_PRETTY) return print_pretty(seconds);
	if (output == UPTIME_OUTPUT_RAW)
		return printf("%llu.%06llu\n",
					   (unsigned long long)seconds,
					   (unsigned long long)((nanoseconds % NANOSECONDS_PER_SECOND) / NANOSECONDS_PER_MICROSECOND)) < 0
					   ? 1
					   : 0;
	return print_normal(seconds);

conflicting_options:
	(void)fprintf(stderr, "uptime: output options cannot be combined\n");
	return 1;
}
