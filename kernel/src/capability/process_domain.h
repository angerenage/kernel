#pragma once

#include <base/process_domain.h>
#include <base/syscall.h>
#include <core/capability.h>
#include <core/process_domain.h>

/* The caller pins domain during publication. The routing object retains its own reference. */
cap_id_t kernel_process_domain_grant(struct process_domain* domain, process_id_t recipient, cap_rights_t rights);

/* Grant a capability to the root domain. */
cap_id_t kernel_process_domain_root_grant(process_id_t recipient);

/* Grant a capability to the current process's domain. */
cap_id_t kernel_process_domain_self_grant(struct process* process);

/* Resolve an authorized domain grant. The caller releases the returned domain. */
syscall_result_t kernel_process_domain_acquire(
		cap_id_t cap, process_id_t caller, cap_rights_t rights, struct process_domain** out);
