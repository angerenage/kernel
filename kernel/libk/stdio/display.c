#include <base/display.h>
#include <hal/serial.h>

void base_display_write(const char* data, size_t length) {
	char output[512];
	size_t used = 0u;

	if (!data) return;

	for (size_t i = 0; i < length; i++) {
		if (data[i] == '\n') output[used++] = '\r';
		output[used++] = data[i];
		if (used >= sizeof(output) - 1u) {
			(void)hal_serial_write(output, used);
			used = 0u;
		}
	}
	if (used != 0u) (void)hal_serial_write(output, used);
}
