#pragma once

#include <stdbool.h>
#include <stddef.h>

struct memory_charge;

/* Create a quota charge nested beneath parent, or a root charge when parent is NULL. */
bool memory_charge_create(size_t quota_bytes, struct memory_charge* parent, struct memory_charge** out_charge);

/* Retain or release one charge reference. A charge is released only after all usage is returned. */
bool memory_charge_retain(struct memory_charge* charge);

/* Release one charge reference and iteratively destroy an unreferenced parent chain. */
void memory_charge_release(struct memory_charge* charge);

/* Reserve or release page-rounded logical allocation capacity through the complete charge hierarchy. */
bool memory_charge_reserve_allocated(struct memory_charge* charge, size_t size);

/* Release page-rounded logical allocation capacity through the complete charge hierarchy. */
void memory_charge_release_allocated(struct memory_charge* charge, size_t size);

/* Account committed physical pages within an existing logical reservation. */
void memory_charge_publish_materialized(struct memory_charge* charge, size_t size);

/* Release physical pages materialized within already allocated capacity. */
void memory_charge_release_materialized(struct memory_charge* charge, size_t size);

/* Read the quota and current aggregate usage of this charge subtree. */
size_t memory_charge_quota(const struct memory_charge* charge);

/* Read the current aggregate logical allocation usage of this charge subtree. */
size_t memory_charge_allocated(const struct memory_charge* charge);

/* Read the current aggregate materialized usage of this charge subtree. */
size_t memory_charge_materialized(const struct memory_charge* charge);

/* Read the logical headroom across this charge and its ancestors. */
size_t memory_charge_available(const struct memory_charge* charge);
