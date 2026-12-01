#pragma once

#include <stdbool.h>

#include <base/interrupt.h>
#include <base/signal.h>
#include <hal/interrupts.h>

struct interrupt;
struct signal;

/* Result returned by interrupt-core operations. */
enum interrupt_result {
	INTERRUPT_OK = 0,
	INTERRUPT_INVALID_ARGUMENTS,
	INTERRUPT_NOT_FOUND,
	INTERRUPT_ALREADY_CLAIMED,
	INTERRUPT_ALREADY_BOUND,
	INTERRUPT_NOT_BOUND,
	INTERRUPT_UNAVAILABLE,
	INTERRUPT_NO_MEMORY,
	INTERRUPT_FAILED,
};

/* Initialize the interrupt core before interrupt objects are created. */
bool interrupt_init(void);

/* Resolve one firmware-visible fixed-source identity into an opaque, non-authoritative token. */
enum interrupt_result interrupt_resolve_source(
		uint64_t controller_register_address, uint32_t local_source_id, interrupt_source_t* out_source);

/* Claim and configure a fixed source without enabling it.  The returned reference must be released. */
enum interrupt_result interrupt_claim_source(interrupt_source_t source, enum interrupt_trigger trigger,
		enum interrupt_polarity polarity, struct interrupt** out_interrupt);

/*
 * Encode a message domain and optional domain-local producer in an opaque context token.
 * Internally, the upper 32 bits hold the domain and the lower 32 bits hold the
 * producer ID.  UINT32_MAX is reserved to represent a NULL producer; combining
 * that value with domain UINT32_MAX is invalid because it aliases the invalid
 * context token.  The encoding grants no authority and may later be replaced.
 */
bool interrupt_message_context_create(
		uint32_t domain, const struct hal_interrupt_message_source* producer, interrupt_message_context_t* out_context);

enum interrupt_result interrupt_resolve_message_context(
		uint64_t controller_register_address, uint32_t producer_id, interrupt_message_context_t* out_context);

/* Allocate a message interrupt and return only its device-programmable message values. */
enum interrupt_result interrupt_allocate_message(
		interrupt_message_context_t context, struct interrupt** out_interrupt, struct interrupt_message* out_message);

/* Acquire one reference to an interrupt that has not begun destruction. */
bool interrupt_retain(struct interrupt* interrupt);

/*
 * Release a reference obtained from an interrupt-core operation.
 * The routing table retains a separate structural reference until destruction.
 */
void interrupt_release(struct interrupt* interrupt);

/* Return public interrupt state without exposing delivery identities. */
enum interrupt_result interrupt_get_info(struct interrupt* interrupt, struct interrupt_info* out_info);

/* Bind an interrupt to exactly one Signal and arm delivery. */
enum interrupt_result interrupt_bind(struct interrupt* interrupt, struct signal* signal);

/* Stop publication and detach the Signal while retaining source ownership. */
enum interrupt_result interrupt_unbind(struct interrupt* interrupt);

/* Complete teardown of a caller-disabled message producer so its event may be reused after destruction. */
enum interrupt_result interrupt_quiesce_message(struct interrupt* interrupt);

/* Permanently disable an interrupt and release its source and delivery identity. */
enum interrupt_result interrupt_destroy(struct interrupt* interrupt);

/* Route one HAL-decoded event to its interrupt object. */
bool interrupt_handle_event(struct hal_interrupt_event event);

/* Rearm the interrupt bound to a Signal after its consumer is ready again. */
void interrupt_signal_ready(signal_id_t signal_id);

/* Prepare detachment of an Interrupt whose bound Signal has begun destruction. */
bool interrupt_signal_destroying(struct interrupt* interrupt, struct signal* signal, bool* out_detachment_prepared);

/* Commit a prepared Signal-side detachment and release both cross-references. */
void interrupt_signal_destroyed(struct interrupt* interrupt, struct signal* signal);

/* Restore both sides of a prepared detachment after Signal destruction rolls back. */
bool interrupt_signal_destroy_rollback(struct interrupt* interrupt, struct signal* signal);
