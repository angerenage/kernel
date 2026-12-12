#include "format.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include <base/display.h>

#define DISPLAY_BUFFER_SIZE 256u

struct format_ctx {
	char* buffer;
	size_t capacity;
	size_t index;
	int count;
	bool bounded;
};

struct format_flags {
	bool left_adjust;
	bool force_sign;
	bool space_sign;
	bool alternate;
	bool zero_pad;
};

enum format_length {
	FORMAT_LENGTH_DEFAULT,
	FORMAT_LENGTH_HH,
	FORMAT_LENGTH_H,
	FORMAT_LENGTH_L,
	FORMAT_LENGTH_LL,
	FORMAT_LENGTH_J,
	FORMAT_LENGTH_Z,
	FORMAT_LENGTH_T,
};

static void emit_char(struct format_ctx* ctx, char ch) {
	if (ctx->bounded) {
		if (ctx->capacity != 0u && ctx->index < ctx->capacity - 1u) ctx->buffer[ctx->index] = ch;
		ctx->index++;
		ctx->count++;
		return;
	}
	if (ctx->index == ctx->capacity) {
		base_display_write(ctx->buffer, ctx->index);
		ctx->index = 0u;
	}
	ctx->buffer[ctx->index++] = ch;
	ctx->count++;
}

static void emit_padding(struct format_ctx* ctx, int count, char pad) {
	while (count-- > 0) {
		emit_char(ctx, pad);
	}
}

static void emit_string(struct format_ctx* ctx, const char* str, int precision, int width, bool left_adjust) {
	int length = 0;
	int padding;

	if (str == NULL) str = "(null)";
	while (str[length] != '\0' && (precision < 0 || length < precision)) length++;
	padding = width - length;
	if (!left_adjust && padding > 0) emit_padding(ctx, padding, ' ');
	for (int index = 0; index < length; index++) emit_char(ctx, str[index]);
	if (left_adjust && padding > 0) emit_padding(ctx, padding, ' ');
}

static void emit_character(struct format_ctx* ctx, char character, int width, bool left_adjust) {
	int padding = width - 1;

	if (!left_adjust && padding > 0) emit_padding(ctx, padding, ' ');
	emit_char(ctx, character);
	if (left_adjust && padding > 0) emit_padding(ctx, padding, ' ');
}

static void emit_unsigned_number(struct format_ctx* ctx, unsigned long long value, unsigned base, bool uppercase,
		int width, int precision, const struct format_flags* flags, char sign, bool force_pointer_prefix) {
	char buffer[32];
	size_t idx = 0;
	char prefix[2];
	size_t prefix_size = 0u;
	size_t zeroes = 0u;
	int padding;
	bool value_is_zero = value == 0u;

	if (value == 0u && precision != 0) {
		buffer[idx++] = '0';
	}
	else if (value != 0u) {
		while (value > 0) {
			unsigned digit = value % base;
			value /= base;
			if (digit < 10) {
				buffer[idx++] = (char)('0' + digit);
			}
			else {
				buffer[idx++] = (char)((uppercase ? 'A' : 'a') + (digit - 10));
			}
		}
	}
	if (force_pointer_prefix) {
		prefix[prefix_size++] = '0';
		prefix[prefix_size++] = 'x';
	}
	else if (flags->alternate && base == 16u && !value_is_zero) {
		prefix[prefix_size++] = '0';
		prefix[prefix_size++] = uppercase ? 'X' : 'x';
	}
	else if (flags->alternate && base == 8u &&
			 ((value_is_zero && idx == 0u) || (!value_is_zero && precision <= (int)idx))) {
		prefix[prefix_size++] = '0';
	}
	if (precision > (int)idx) zeroes = (size_t)(precision - (int)idx);
	padding = width - (int)(idx + zeroes + prefix_size + (sign != '\0' ? 1u : 0u));
	if (!flags->left_adjust && !(flags->zero_pad && precision < 0) && padding > 0) emit_padding(ctx, padding, ' ');
	if (sign != '\0') emit_char(ctx, sign);
	for (size_t index = 0u; index < prefix_size; index++) emit_char(ctx, prefix[index]);
	if (!flags->left_adjust && flags->zero_pad && precision < 0 && padding > 0) emit_padding(ctx, padding, '0');
	emit_padding(ctx, (int)zeroes, '0');
	while (idx > 0) {
		emit_char(ctx, buffer[--idx]);
	}
	if (flags->left_adjust && padding > 0) emit_padding(ctx, padding, ' ');
}

static void emit_signed_number(
		struct format_ctx* ctx, long long value, int width, int precision, const struct format_flags* flags) {
	char sign = value < 0 ? '-' : flags->force_sign ? '+' : flags->space_sign ? ' ' : '\0';
	unsigned long long magnitude = value < 0 ? 0ull - (unsigned long long)value : (unsigned long long)value;
	emit_unsigned_number(ctx, magnitude, 10u, false, width, precision, flags, sign, false);
}

#ifdef BASE_FORMAT_FLOAT
static void emit_general_float(struct format_ctx* ctx, double value, int width, int precision, bool zero_pad,
		bool left_adjust, bool uppercase) {
	char output[384];
	char digits[17];
	size_t size = 0u;
	bool negative = __builtin_signbit(value);

	if (negative) value = -value;
	if (__builtin_isnan(value)) {
		output[size++] = uppercase ? 'N' : 'n';
		output[size++] = uppercase ? 'A' : 'a';
		output[size++] = uppercase ? 'N' : 'n';
	}
	else if (__builtin_isinf(value)) {
		if (negative) output[size++] = '-';
		output[size++] = uppercase ? 'I' : 'i';
		output[size++] = uppercase ? 'N' : 'n';
		output[size++] = uppercase ? 'F' : 'f';
	}
	else if (value == 0.0) {
		if (negative) output[size++] = '-';
		output[size++] = '0';
	}
	else {
		int exponent = 0;
		double normalized = value;
		if (precision < 0) precision = 6;
		if (precision == 0) precision = 1;
		if (precision > (int)sizeof(digits)) precision = (int)sizeof(digits);

		while (normalized >= 10.0) {
			normalized /= 10.0;
			exponent++;
		}
		while (normalized < 1.0) {
			normalized *= 10.0;
			exponent--;
		}
		double rounding = 0.5;
		for (int index = 1; index < precision; index++) rounding /= 10.0;
		normalized += rounding;
		if (normalized >= 10.0) {
			normalized /= 10.0;
			exponent++;
		}
		for (int index = 0; index < precision; index++) {
			int digit = (int)normalized;
			digits[index] = (char)('0' + digit);
			normalized = (normalized - (double)digit) * 10.0;
		}
		int significant = precision;
		while (significant > 1 && digits[significant - 1] == '0') significant--;
		if (negative) output[size++] = '-';
		if (exponent < -4 || exponent >= precision) {
			output[size++] = digits[0];
			if (significant > 1) {
				output[size++] = '.';
				for (int index = 1; index < significant; index++) output[size++] = digits[index];
			}
			output[size++] = uppercase ? 'E' : 'e';
			output[size++] = exponent < 0 ? '-' : '+';
			unsigned exponent_value = exponent < 0 ? (unsigned)-exponent : (unsigned)exponent;
			char exponent_digits[3];
			size_t exponent_size = 0u;
			do {
				exponent_digits[exponent_size++] = (char)('0' + exponent_value % 10u);
				exponent_value /= 10u;
			} while (exponent_value != 0u);
			while (exponent_size < 2u) exponent_digits[exponent_size++] = '0';
			while (exponent_size != 0u) output[size++] = exponent_digits[--exponent_size];
		}
		else if (exponent >= 0) {
			for (int index = 0; index <= exponent; index++) output[size++] = index < precision ? digits[index] : '0';
			if (significant > exponent + 1) {
				output[size++] = '.';
				for (int index = exponent + 1; index < significant; index++) output[size++] = digits[index];
			}
		}
		else {
			output[size++] = '0';
			output[size++] = '.';
			for (int index = -1; index > exponent; index--) output[size++] = '0';
			for (int index = 0; index < significant; index++) output[size++] = digits[index];
		}
	}

	int padding = width - (int)size;
	if (padding > 0 && zero_pad && !left_adjust && size != 0u && output[0] == '-') {
		emit_char(ctx, '-');
		emit_padding(ctx, padding, '0');
		for (size_t index = 1u; index < size; index++) emit_char(ctx, output[index]);
		return;
	}
	if (padding > 0 && !left_adjust) emit_padding(ctx, padding, zero_pad ? '0' : ' ');
	for (size_t index = 0u; index < size; index++) emit_char(ctx, output[index]);
	if (padding > 0 && left_adjust) emit_padding(ctx, padding, ' ');
}
#endif

static unsigned long long read_unsigned(va_list* args, enum format_length length) {
	switch (length) {
	case FORMAT_LENGTH_HH:
		return (unsigned char)va_arg(*args, unsigned int);
	case FORMAT_LENGTH_H:
		return (unsigned short)va_arg(*args, unsigned int);
	case FORMAT_LENGTH_LL:
		return va_arg(*args, unsigned long long);
	case FORMAT_LENGTH_L:
		return va_arg(*args, unsigned long);
	case FORMAT_LENGTH_J:
		return va_arg(*args, uintmax_t);
	case FORMAT_LENGTH_Z:
	case FORMAT_LENGTH_T:
		return va_arg(*args, size_t);
	default:
		return va_arg(*args, unsigned int);
	}
}

static long long read_signed(va_list* args, enum format_length length) {
	switch (length) {
	case FORMAT_LENGTH_HH:
		return (signed char)va_arg(*args, int);
	case FORMAT_LENGTH_H:
		return (short)va_arg(*args, int);
	case FORMAT_LENGTH_LL:
		return va_arg(*args, long long);
	case FORMAT_LENGTH_L:
		return va_arg(*args, long);
	case FORMAT_LENGTH_J:
		return va_arg(*args, intmax_t);
	case FORMAT_LENGTH_Z:
	case FORMAT_LENGTH_T:
		return va_arg(*args, ptrdiff_t);
	default:
		return va_arg(*args, int);
	}
}

static void format_internal(struct format_ctx* ctx, const char* format, va_list* args) {
	while (*format) {
		if (*format != '%') {
			emit_char(ctx, *format++);
			continue;
		}

		format++;
		if (*format == '%') {
			emit_char(ctx, '%');
			format++;
			continue;
		}

		struct format_flags flags = {0};
		int width = 0;
		int precision = -1;

		for (;;) {
			switch (*format) {
			case '-':
				flags.left_adjust = true;
				format++;
				continue;
			case '+':
				flags.force_sign = true;
				format++;
				continue;
			case ' ':
				flags.space_sign = true;
				format++;
				continue;
			case '#':
				flags.alternate = true;
				format++;
				continue;
			case '0':
				flags.zero_pad = true;
				format++;
				continue;
			default:
				break;
			}
			break;
		}
		if (*format == '*') {
			width = va_arg(*args, int);
			format++;
			if (width < 0) {
				flags.left_adjust = true;
				width = width == INT_MIN ? INT_MAX : -width;
			}
		}
		else
			while (*format >= '0' && *format <= '9') {
				width = width * 10 + (*format - '0');
				format++;
			}
		if (flags.left_adjust) flags.zero_pad = false;

		if (*format == '.') {
			format++;
			precision = 0;
			if (*format == '*') {
				precision = va_arg(*args, int);
				if (precision < 0) precision = -1;
				format++;
			}
			else {
				while (*format >= '0' && *format <= '9') {
					precision = precision * 10 + (*format - '0');
					format++;
				}
			}
		}

		enum format_length length = FORMAT_LENGTH_DEFAULT;
		if (*format == 'h') {
			format++;
			length = FORMAT_LENGTH_H;
			if (*format == 'h') {
				length = FORMAT_LENGTH_HH;
				format++;
			}
		}
		else if (*format == 'l') {
			format++;
			length = FORMAT_LENGTH_L;
			if (*format == 'l') {
				length = FORMAT_LENGTH_LL;
				format++;
			}
		}
		else if (*format == 'j') {
			length = FORMAT_LENGTH_J;
			format++;
		}
		else if (*format == 'z') {
			length = FORMAT_LENGTH_Z;
			format++;
		}
		else if (*format == 't') {
			length = FORMAT_LENGTH_T;
			format++;
		}

		char spec = *format ? *format++ : '\0';
		switch (spec) {
		case 'c': {
			char ch = (char)va_arg(*args, int);
			emit_character(ctx, ch, width, flags.left_adjust);
			break;
		}
		case 's': {
			const char* str = va_arg(*args, const char*);
			emit_string(ctx, str, precision, width, flags.left_adjust);
			break;
		}
		case 'd':
		case 'i': {
			emit_signed_number(ctx, read_signed(args, length), width, precision, &flags);
			break;
		}
		case 'u': {
			emit_unsigned_number(ctx, read_unsigned(args, length), 10u, false, width, precision, &flags, '\0', false);
			break;
		}
		case 'o': {
			emit_unsigned_number(ctx, read_unsigned(args, length), 8u, false, width, precision, &flags, '\0', false);
			break;
		}
		case 'x':
		case 'X': {
			emit_unsigned_number(
					ctx, read_unsigned(args, length), 16u, spec == 'X', width, precision, &flags, '\0', false);
			break;
		}
		case 'p': {
			uintptr_t value = (uintptr_t)va_arg(*args, void*);
			struct format_flags pointer_flags = flags;
			pointer_flags.zero_pad = true;
			emit_unsigned_number(ctx,
					value,
					16u,
					false,
					width == 0 ? (int)(sizeof(uintptr_t) * 2u + 2u) : width,
					(int)(sizeof(uintptr_t) * 2u),
					&pointer_flags,
					'\0',
					true);
			break;
		}
		case '%': {
			emit_character(ctx, '%', width, flags.left_adjust);
			break;
		}
#ifdef BASE_FORMAT_FLOAT
		case 'g':
		case 'G':
			emit_general_float(
					ctx, va_arg(*args, double), width, precision, flags.zero_pad, flags.left_adjust, spec == 'G');
			break;
#endif
		default:
			emit_char(ctx, '%');
			if (spec) {
				emit_char(ctx, spec);
			}
			break;
		}
	}
}

int format_to_display(const char* format, va_list* args) {
	char buffer[DISPLAY_BUFFER_SIZE];
	struct format_ctx ctx = {
		.buffer = buffer,
		.capacity = sizeof(buffer),
		.index = 0u,
		.count = 0,
	};

	format_internal(&ctx, format, args);
	if (ctx.index != 0u) base_display_write(ctx.buffer, ctx.index);
	return ctx.count;
}

int format_to_buffer(char* buffer, const char* format, va_list* args) {
	return format_to_buffer_size(buffer, SIZE_MAX, format, args);
}

int format_to_buffer_size(char* buffer, size_t size, const char* format, va_list* args) {
	if (format == NULL || (buffer == NULL && size != 0u)) return -1;

	struct format_ctx ctx = {
		.buffer = buffer,
		.capacity = size,
		.index = 0u,
		.count = 0,
		.bounded = true,
	};

	format_internal(&ctx, format, args);
	if (size != 0u) ctx.buffer[ctx.index < size ? ctx.index : size - 1u] = '\0';
	return ctx.count;
}
