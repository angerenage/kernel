#pragma once

#include <stddef.h>
#include <stdint.h>

#include <base/cap.h>
#include <base/process.h>
#include <base/syscall.h>
#include <boot/info.h>

/* Create the singleton modules-provider capability object and its immutable inventory state. */
bool kernel_capability_boot_module_provider_init(void);

/* Report whether a boot-module inventory was published successfully. */
bool kernel_capability_boot_module_provider_available(void);

/* Grant the modules-provider capability to a process. */
cap_id_t kernel_capability_boot_module_provider_grant(process_id_t recipient);

/* Create a capability for the boot module at the given index. Returns CAP_ID_INVALID on failure. */
cap_id_t kernel_capability_boot_module_grant(size_t module_index, process_id_t recipient);

/* Resolve an authorized boot-module capability to its immutable kernel descriptor. */
syscall_result_t kernel_capability_boot_module_get(
		cap_id_t module_cap, process_id_t caller, cap_rights_t required_rights, const struct boot_module** out_module);
