#include <system/display.h>

#include "init.h"
#include "launcher.h"
#include "serial_stream.h"
#include "supervisor.h"

int main() {
	cap_id_t registry_process_cap = CAP_ID_INVALID;

	if (serial_stream_create(g_init.serial_cap, &g_init.serial_stream_cap) != SYSCALL_STATUS_OK) return 1;
	if (display_set_standard_streams(CAP_ID_INVALID, g_init.serial_stream_cap, g_init.serial_stream_cap) !=
			SYSCALL_STATUS_OK)
		return 1;
	if (!bootstrap_launch_registry(&g_init, &registry_process_cap)) return 1;
	return supervisor_run(&g_init, registry_process_cap);
}
