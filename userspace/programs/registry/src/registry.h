#pragma once

#include <stdbool.h>

#include <base/channel.h>

#include <runtime/registry.h>

struct registry_advertise_transaction;
struct registry_withdraw_transaction;
struct registry_unwatch_transaction;

/* Bind registry state to the server channel used for watch-owner liveness objects. */
bool registry_state_initialize(channel_id_t endpoint);

/* Prepare an advertisement change without publishing it before reply acknowledgement. */
enum registry_status registry_state_advertise_prepare(process_id_t registry_pid, process_id_t owner,
		const struct registry_service_selector* selector, uint32_t minor, cap_id_t capability,
		cap_rights_t client_rights, struct registry_advertise_transaction** out_transaction);

/* Commit an acknowledged advertisement change or discard it after reply rejection. */
void registry_state_advertise_finish(struct registry_advertise_transaction* transaction, bool commit);

/* Prepare withdrawal without removing the advertisement before reply acknowledgement. */
enum registry_status registry_state_withdraw_prepare(process_id_t owner,
		const struct registry_service_selector* selector, struct registry_withdraw_transaction** out_transaction);

/* Commit an acknowledged withdrawal or leave the advertisement unchanged. */
void registry_state_withdraw_finish(struct registry_withdraw_transaction* transaction, bool commit);

/* Acquire and delegate one named compatible service to the caller. */
enum registry_status registry_state_acquire(process_id_t caller, const struct registry_protocol_query* query,
		const char* service, struct registry_service_handle* out_handle);

/* Grant an advertised capability directly to a launched process with selected rights. */
enum registry_status registry_state_grant(process_id_t target, const struct registry_protocol_query* query,
		const char* service, cap_rights_t rights, cap_id_t* out_capability);

/* Report whether one exact service is currently advertised. */
bool registry_state_contains(const struct registry_service_selector* selector);

/* Fetch an offset/size page of compatible service metadata and the current total. */
enum registry_status registry_state_enumerate(const struct registry_protocol_query* query, uint64_t offset,
		uint64_t size, struct registry_service_info* entries, uint64_t* out_returned, uint64_t* out_total);

/* Fetch an offset/size page of immediate children below a namespace. */
enum registry_status registry_state_browse(const char* namespace_path, uint64_t offset, uint64_t size,
		struct registry_browse_entry* entries, uint64_t* out_returned, uint64_t* out_total);

/* Register a protocol watch and send its initial counter value. */
enum registry_status registry_state_watch(process_id_t owner, const struct registry_protocol_query* query,
		cap_id_t signal_capability, uint64_t* out_subscription_id, uint64_t* out_counter);

/* Prepare watch removal without changing state before reply acknowledgement. */
enum registry_status registry_state_unwatch_prepare(
		process_id_t owner, uint64_t subscription_id, struct registry_unwatch_transaction** out_transaction);

/* Commit an acknowledged watch removal or leave the watch unchanged. */
void registry_state_unwatch_finish(struct registry_unwatch_transaction* transaction, bool commit);

/* Remove a newly-created watch after its registration reply is rejected. */
void registry_state_discard_watch(process_id_t owner, uint64_t subscription_id);

/* Retire a watch after its owner loses the corresponding liveness grant. */
void registry_state_handle_channel_event(const struct channel_event* event);

/* Validate a normalized namespace path, optionally accepting the root path. */
bool registry_state_namespace_valid(const char* namespace_path, bool allow_root);

/* Validate one protocol, service, or namespace-component name. */
bool registry_state_name_valid(const char* name);

/* Validate all names carried by a protocol query. */
bool registry_state_query_valid(const struct registry_protocol_query* query);

/* Validate all names carried by a service selector. */
bool registry_state_selector_valid(const struct registry_service_selector* selector);
