#include <libc/inttypes.h>
#include <ctype.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <criterion/criterion.h>

Test(base_libc, classifies_ascii_characters) {
	cr_assert((isalnum)('A'));
	cr_assert((isalpha)('z'));
	cr_assert((isdigit)('7'));
	cr_assert((isspace)('\n'));
	cr_assert((isxdigit)('f'));
	cr_assert_not((isalpha)('4'));
	cr_assert_eq((tolower)('Q'), 'q');
	cr_assert_eq((toupper)('q'), 'Q');
}

Test(base_libc, searches_strings) {
	const char* value = "keyboard layout";
	cr_assert_eq(strchr(value, 'b'), value + 3);
	cr_assert_eq(strrchr(value, 'a'), value + 10);
	cr_assert_eq(strrchr(value, '\0'), value + strlen(value));
	cr_assert_eq(strchr(value, '\0'), value + strlen(value));
	cr_assert_null(strchr(value, 'z'));
	cr_assert_null(strrchr(value, 'z'));
	cr_assert_eq(strstr(value, "board"), value + 3);
	cr_assert_eq(strstr(value, ""), value);
	cr_assert_null(strstr(value, "mouse"));
}

Test(base_libc, copies_and_concatenates_strings) {
	char buffer[16];
	char padded[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
	char* (*copy_bounded)(char* restrict, const char* restrict, size_t) = strncpy;

	cr_assert_eq(strcpy(buffer, "frame"), buffer);
	cr_assert_eq(strcat(buffer, "buffer"), buffer);
	cr_assert_str_eq(buffer, "framebuffer");
	cr_assert_eq(strncpy(padded, "PS/2", sizeof(padded)), padded);
	cr_assert_arr_eq(padded, ((const char[8]){'P', 'S', '/', '2', 0, 0, 0, 0}), sizeof(padded));
	copy_bounded(padded, "keyboard", 4u);
	cr_assert_arr_eq(padded, ((const char[4]){'k', 'e', 'y', 'b'}), 4u);
}

static int compare_ints(const void* left, const void* right) {
	int lhs = *(const int*)left;
	int rhs = *(const int*)right;
	return (lhs > rhs) - (lhs < rhs);
}

Test(base_libc, sorts_arrays) {
	int values[] = {4, -2, 4, 0, 9, 1};
	int expected[] = {-2, 0, 1, 4, 4, 9};

	qsort(values, sizeof(values) / sizeof(values[0]), sizeof(values[0]), compare_ints);
	cr_assert_arr_eq(values, expected, sizeof(values));
}

Test(base_libc, converts_integers_and_reals) {
	char* end;
	cr_assert_eq(strtol(" -0x2a trailing", &end, 0), -42);
	cr_assert_str_eq(end, " trailing");
	cr_assert_eq(strtol("999999999999999999999999", &end, 10), LONG_MAX);
	cr_assert_eq(strtoull("18446744073709551615!", &end, 10), ULLONG_MAX);
	cr_assert_str_eq(end, "!");
	cr_assert_eq(strtoull("18446744073709551616", &end, 10), ULLONG_MAX);
	cr_assert_eq(strtoull("-1", &end, 10), ULLONG_MAX);
	cr_assert_str_eq(end, "");

	double value = strtod("  -12.5e2!", &end);
	cr_assert_float_eq(value, -1250.0, 0.000001);
	cr_assert_str_eq(end, "!");
}

Test(base_libc, formats_bounded_strings_and_reals) {
	char buffer[32];
	char small[5];
	int (*format_string)(char* restrict, size_t, const char* restrict, ...) = snprintf;
	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%s:%ld:%g", "value", 42l, 123.5), 14);
	cr_assert_str_eq(buffer, "value:42:123.5");
	cr_assert_eq(format_string(small, sizeof(small), "abcdef"), 6);
	cr_assert_str_eq(small, "abcd");
	cr_assert_eq(snprintf(NULL, 0u, "%g", 0.0000125), 8);
}

Test(base_libc, formats_standard_field_layout) {
	char buffer[96];
	const char* expected = "go    |+0007|0x00002a|    7|0003|  nam|012";
	int written = snprintf(
			buffer, sizeof(buffer), "%-6s|%+05d|%#08x|% 5d|%.4u|%*.*s|%#o", "go", 7, 42u, 7, 3u, 5, 3, "name", 10u);

	cr_assert_eq(written, (int)strlen(expected));
	cr_assert_str_eq(buffer, expected);
	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%hhd:%hhu:%jd", 258, 258u, (intmax_t)-9), 6);
	cr_assert_str_eq(buffer, "2:2:-9");
	cr_assert_eq(snprintf(buffer,
						 sizeof(buffer),
						 "%hd:%hu:%lld:%llu:%zd:%zu:%td:%tu",
						 (int)-3,
						 (unsigned)4u,
						 (long long)-5,
						 6ull,
						 (ptrdiff_t)-7,
						 (size_t)8u,
						 (ptrdiff_t)-9,
						 (size_t)10u),
			20);
	cr_assert_str_eq(buffer, "-3:4:-5:6:-7:8:-9:10");
}

Test(base_libc, formats_integer_edges_and_pointers) {
	char buffer[96];

	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%*.*d|%.0u|%#.0o|%#.0x", -6, 4, 12, 0u, 0u, 0u), 10);
	cr_assert_str_eq(buffer, "0012  ||0|");
	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%p", (void*)(uintptr_t)0x2au), 2 + (int)(sizeof(uintptr_t) * 2u));
	cr_assert_str_eq(buffer, "0x000000000000002a");
}

Test(base_libc, formats_fixed_width_integers) {
	char buffer[128];
	const char* expected = "-12|-345|52|1234567890123456789|7f|2A";
	int written = snprintf(buffer,
			sizeof(buffer),
			"%" PRId8 "|%" PRIi16 "|%" PRIo32 "|%" PRIu64 "|%" PRIxPTR "|%" PRIXMAX,
			(int8_t)-12,
			(int16_t)-345,
			(uint32_t)42u,
			(uint64_t)1234567890123456789ull,
			(uintptr_t)0x7fu,
			(uintmax_t)42u);

	cr_assert_eq(written, (int)strlen(expected));
	cr_assert_str_eq(buffer, expected);
}

Test(base_libc, formats_uppercase_general_reals) {
	char buffer[32];

	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%G", 12500000.0), 8);
	cr_assert_str_eq(buffer, "1.25E+07");
	cr_assert_eq(snprintf(buffer, sizeof(buffer), "%G:%G", __builtin_inf(), __builtin_nan("")), 7);
	cr_assert_str_eq(buffer, "INF:NAN");
}

Test(base_libc, exposes_the_c_locale) {
	cr_assert_str_eq(setlocale(0, NULL), "C");
	cr_assert_str_eq(setlocale(LC_NUMERIC, "POSIX"), "C");
	cr_assert_null(setlocale(0, "fr_FR.UTF-8"));
	cr_assert_str_eq(localeconv()->decimal_point, ".");
}
