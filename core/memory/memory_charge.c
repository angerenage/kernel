#include <stdint.h>
#include <stdlib.h>

#include <hal/hcf.h>
#include <core/memory_charge.h>

struct memory_charge {
	struct memory_charge* parent;
	uint64_t reference_count;
	size_t quota_bytes;
	size_t allocated_bytes;
	size_t materialized_bytes;
};

static bool reserve_counter(struct memory_charge* charge, size_t amount) {
	size_t current;

	if (charge == NULL || amount == 0u) return false;
	current = __atomic_load_n(&charge->allocated_bytes, __ATOMIC_ACQUIRE);
	for (;;) {
		if (current > charge->quota_bytes || amount > charge->quota_bytes - current) return false;
		if (__atomic_compare_exchange_n(
					&charge->allocated_bytes, &current, current + amount, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			return true;
	}
}

static void release_counter(struct memory_charge* charge, size_t amount, bool materialized) {
	size_t* counter;
	size_t previous;

	if (charge == NULL || amount == 0u) hcf();
	counter = materialized ? &charge->materialized_bytes : &charge->allocated_bytes;
	previous = __atomic_fetch_sub(counter, amount, __ATOMIC_ACQ_REL);
	if (previous < amount) hcf();
}

static bool reserve(struct memory_charge* charge, size_t amount) {
	struct memory_charge* current;
	struct memory_charge* rollback;

	if (charge == NULL || amount == 0u) return false;
	for (current = charge; current != NULL; current = current->parent) {
		if (reserve_counter(current, amount)) continue;
		for (rollback = charge; rollback != current; rollback = rollback->parent)
			release_counter(rollback, amount, false);
		return false;
	}
	return true;
}

static void release_usage(struct memory_charge* charge, size_t amount, bool materialized) {
	for (struct memory_charge* current = charge; current != NULL; current = current->parent)
		release_counter(current, amount, materialized);
}

bool memory_charge_create(size_t quota_bytes, struct memory_charge* parent, struct memory_charge** out_charge) {
	struct memory_charge* charge;

	if (out_charge != NULL) *out_charge = NULL;
	if (out_charge == NULL || quota_bytes == 0u) return false;
	if (parent != NULL && quota_bytes > memory_charge_quota(parent)) return false;
	charge = calloc(1u, sizeof(*charge));
	if (charge == NULL) return false;
	if (parent != NULL && !memory_charge_retain(parent)) {
		free(charge);
		return false;
	}
	charge->parent = parent;
	charge->reference_count = 1u;
	charge->quota_bytes = quota_bytes;
	*out_charge = charge;
	return true;
}

bool memory_charge_retain(struct memory_charge* charge) {
	uint64_t current;

	if (charge == NULL) return false;
	current = __atomic_load_n(&charge->reference_count, __ATOMIC_ACQUIRE);
	for (;;) {
		if (current == 0u || current == UINT64_MAX) return false;
		if (__atomic_compare_exchange_n(
					&charge->reference_count, &current, current + 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			return true;
	}
}

void memory_charge_release(struct memory_charge* charge) {
	while (charge != NULL) {
		uint64_t previous = __atomic_fetch_sub(&charge->reference_count, 1u, __ATOMIC_ACQ_REL);
		struct memory_charge* parent;

		if (previous == 0u) hcf();
		if (previous != 1u) return;
		if (__atomic_load_n(&charge->allocated_bytes, __ATOMIC_ACQUIRE) != 0u ||
				__atomic_load_n(&charge->materialized_bytes, __ATOMIC_ACQUIRE) != 0u)
			hcf();
		parent = charge->parent;
		free(charge);
		charge = parent;
	}
}

bool memory_charge_reserve_allocated(struct memory_charge* charge, size_t size) {
	return reserve(charge, size);
}

void memory_charge_release_allocated(struct memory_charge* charge, size_t size) {
	release_usage(charge, size, false);
}

void memory_charge_publish_materialized(struct memory_charge* charge, size_t size) {
	/* The backing already owns the logical reservation at every level.
	 * Only non-overlapping, committed extents may be published here. */
	if (charge == NULL || size == 0u) hcf();
	for (struct memory_charge* current = charge; current != NULL; current = current->parent) {
		size_t previous = __atomic_fetch_add(&current->materialized_bytes, size, __ATOMIC_ACQ_REL);
		if (previous > current->quota_bytes || size > current->quota_bytes - previous) hcf();
	}
}

void memory_charge_release_materialized(struct memory_charge* charge, size_t size) {
	release_usage(charge, size, true);
}

size_t memory_charge_quota(const struct memory_charge* charge) {
	return charge == NULL ? 0u : charge->quota_bytes;
}

size_t memory_charge_allocated(const struct memory_charge* charge) {
	return charge == NULL ? 0u : __atomic_load_n(&charge->allocated_bytes, __ATOMIC_ACQUIRE);
}

size_t memory_charge_materialized(const struct memory_charge* charge) {
	return charge == NULL ? 0u : __atomic_load_n(&charge->materialized_bytes, __ATOMIC_ACQUIRE);
}

size_t memory_charge_available(const struct memory_charge* charge) {
	size_t available = SIZE_MAX;

	for (const struct memory_charge* current = charge; current != NULL; current = current->parent) {
		size_t allocated = memory_charge_allocated(current);
		if (allocated > current->quota_bytes) hcf();
		if (current->quota_bytes - allocated < available) available = current->quota_bytes - allocated;
	}
	return available == SIZE_MAX ? 0u : available;
}
