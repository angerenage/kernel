#include <libc/stdlib.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include <base/cap.h>
#include <hal/hcf.h>
#include <core/capability.h>
#include <core/capability_call.h>
#include <core/lock.h>
#include <core/process.h>

#define CAP_ID_TABLE_MIN 1u
#define CAP_ID_TABLE_MAX UINT64_MAX
#define CAP_OBJECT_UNREGISTER_BATCH 16u

struct cap_event_batch {
	struct cap_object* head;
	struct cap_object* tail;
	struct capability* grant_change_head;
	struct capability* grant_change_tail;
};

static struct id_table cap_object_table = ID_TABLE_INITIALIZER("cap_object_table", CAP_ID_TABLE_MIN, CAP_ID_TABLE_MAX);

static struct id_table capability_table = ID_TABLE_INITIALIZER("capability_table", CAP_ID_TABLE_MIN, CAP_ID_TABLE_MAX);

static struct spinlock capability_topology_lock =
		SPINLOCK_INIT_CLASS("capability_topology", SPINLOCK_ORDER_CAPABILITY, SPINLOCK_FLAG_IRQSAVE);

static struct cap_object* capability_object_locked(cap_object_id_t id, struct cap_object* unpublished_object);
static enum cap_result cap_is_authorized_locked(process_id_t caller, struct capability* cap, bool full_revocation);

static bool cap_object_is_published_locked(const struct cap_object* object) {
	return object != NULL && object->cap_object_id != CAP_OBJECT_ID_INVALID &&
	       id_table_lookup(&cap_object_table, object->cap_object_id) == object;
}

static bool cap_object_zero_grants_eligible_locked(const struct cap_object* object) {
	return cap_object_is_published_locked(object) && object->grant_count == 0u && object->active_calls == 0u;
}

static void cap_object_schedule_event_locked(struct cap_object* object, struct cap_event_batch* batch) {
	if (batch == NULL || object == NULL || (object->endpoint == NULL && object->event_handler == NULL) ||
			!cap_object_zero_grants_eligible_locked(object) || object->event_pending)
		return;
	object->event_pending = true;
	object->event_next = NULL;
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);
	if (batch->tail == NULL) batch->head = object;
	else batch->tail->event_next = object;
	batch->tail = object;
}

static void capability_schedule_grant_change_locked(
		struct capability* capability, struct cap_object* object, struct cap_event_batch* batch) {
	if (capability == NULL || object == NULL || object->grant_change == NULL || batch == NULL) return;
	capability->grant_change_rights = cap_rights(capability);
	capability->grant_change_removed = cap_is_removed(capability);
	if (capability->grant_change_pending) return;
	capability->grant_change_pending = true;
	capability->grant_change_next = NULL;
	capability->grant_change_object = object;
	(void)__atomic_add_fetch(&capability->reference_count, 1u, __ATOMIC_RELAXED);
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);
	if (batch->grant_change_tail == NULL) batch->grant_change_head = capability;
	else batch->grant_change_tail->grant_change_next = capability;
	batch->grant_change_tail = capability;
}

static void capability_dispatch_grant_changes(struct cap_event_batch* batch) {
	struct capability* capability;
	if (batch == NULL) return;
	while ((capability = batch->grant_change_head) != NULL) {
		struct cap_object* object = capability->grant_change_object;
		batch->grant_change_head = capability->grant_change_next;
		if (batch->grant_change_head == NULL) batch->grant_change_tail = NULL;
		capability->grant_change_next = NULL;

		for (;;) {
			cap_rights_t rights;
			bool removed;
			struct irq_state state = spinlock_lock_irqsave(&capability_topology_lock);
			rights = capability->grant_change_rights;
			removed = capability->grant_change_removed;
			spinlock_unlock_irqrestore(&capability_topology_lock, state);

			object->grant_change(object->object_id, capability->cap_id, capability->target, rights, removed);

			state = spinlock_lock_irqsave(&capability_topology_lock);
			if (rights == capability->grant_change_rights && removed == capability->grant_change_removed) {
				capability->grant_change_pending = false;
				capability->grant_change_object = NULL;
				spinlock_unlock_irqrestore(&capability_topology_lock, state);
				break;
			}
			spinlock_unlock_irqrestore(&capability_topology_lock, state);
		}
		cap_object_release(object);
		cap_release(capability);
	}
}

static void cap_object_dispatch_events(struct cap_event_batch* batch) {
	struct cap_object* object;
	if (batch == NULL) return;
	capability_dispatch_grant_changes(batch);
	while ((object = batch->head) != NULL) {
		cap_object_event_handler_t handler = NULL;
		struct channel* endpoint = NULL;
		struct cap_object* next = object->event_next;
		batch->head = next;
		if (batch->head == NULL) batch->tail = NULL;
		object->event_next = NULL;

		struct irq_state state = spinlock_lock_irqsave(&capability_topology_lock);
		if (object->event_pending && cap_object_zero_grants_eligible_locked(object)) {
			endpoint = object->endpoint;
			handler = object->event_handler;
			if (endpoint == NULL) object->event_pending = false;
		}
		else {
			object->event_pending = false;
		}
		spinlock_unlock_irqrestore(&capability_topology_lock, state);

		if (endpoint != NULL) {
			if (channel_enqueue_cap_event(endpoint, object)) continue;
			state = spinlock_lock_irqsave(&capability_topology_lock);
			object->event_pending = false;
			spinlock_unlock_irqrestore(&capability_topology_lock, state);
		}
		else if (handler != NULL) {
			handler(object, CAP_OBJECT_EVENT_ZERO_GRANTS);
		}
		cap_object_release(object);
	}
}

static struct capability* capability_subtree_next_locked(
		struct capability* root, struct capability* current, bool descend) {
	if (root == NULL || current == NULL) return NULL;
	if (descend && current->first_child != NULL) return current->first_child;

	while (current != root) {
		if (current->next_sibling != NULL) return current->next_sibling;
		current = current->parent;
		if (current == NULL) return NULL;
	}
	return NULL;
}

static void capability_set_subtree_removed_locked(struct capability* root, bool removed) {
	struct capability* current = root;

	while (current != NULL) {
		__atomic_store_n(&current->removed, removed, __ATOMIC_RELEASE);
		current = capability_subtree_next_locked(root, current, true);
	}
}

static void capability_remove_subtree_rights_locked(
		struct capability* root, cap_rights_t rights, struct cap_event_batch* batch) {
	struct capability* current = root;

	while (current != NULL) {
		if (current != root && current->lifetime_only) {
			current = capability_subtree_next_locked(root, current, false);
			continue;
		}
		cap_rights_t previous = __atomic_fetch_and(&current->rights, ~rights, __ATOMIC_ACQ_REL);
		if ((previous & rights) != 0u) {
			struct cap_object* object = capability_object_locked(current->cap_object_id, NULL);
			capability_schedule_grant_change_locked(current, object, batch);
		}
		current = capability_subtree_next_locked(root, current, true);
	}
}

static struct capability* capability_subtree_first_leaf_locked(struct capability* root) {
	struct capability* current = root;

	while (current != NULL && current->first_child != NULL) current = current->first_child;
	return current;
}

static struct capability* capability_subtree_postorder_next_locked(
		struct capability* root, struct capability* current) {
	struct capability* next;

	if (root == NULL || current == NULL || current == root) return NULL;
	if (current->next_sibling == NULL) return current->parent;

	next = current->next_sibling;
	while (next->first_child != NULL) next = next->first_child;
	return next;
}

static void capability_attach_locked(struct capability* capability) {
	struct capability* parent;

	if (capability == NULL || capability->parent == NULL) return;
	parent = capability->parent;
	capability->next_sibling = parent->first_child;
	parent->first_child = capability;
}

static bool capability_detach_locked(struct capability* capability) {
	struct capability** link;
	struct capability* parent;

	if (capability == NULL) return false;
	parent = capability->parent;
	if (parent == NULL) {
		capability->next_sibling = NULL;
		return true;
	}

	link = &parent->first_child;
	while (*link != NULL && *link != capability) link = &(*link)->next_sibling;
	if (*link != capability) return false;

	*link = capability->next_sibling;
	capability->parent = NULL;
	capability->next_sibling = NULL;
	return true;
}

static bool capability_is_published_locked(struct capability* capability) {
	if (capability == NULL || capability->cap_id == CAP_ID_INVALID) return false;
	if (__atomic_load_n(&capability->removed, __ATOMIC_ACQUIRE)) return false;
	return id_table_lookup(&capability_table, (id_table_id_t)capability->cap_id) == capability;
}

static struct cap_object* capability_object_locked(cap_object_id_t id, struct cap_object* unpublished_object) {
	if (unpublished_object != NULL && unpublished_object->cap_object_id == id) return unpublished_object;
	return id_table_lookup(&cap_object_table, id);
}

static void capability_grant_removed_locked(
		struct capability* capability, struct cap_object* unpublished_object, struct cap_event_batch* batch) {
	struct cap_object* object;
	if (capability == NULL) return;
	object = capability_object_locked(capability->cap_object_id, unpublished_object);
	if (object == NULL || object->grant_count == 0u) hcf();
	object->grant_count--;
	capability_schedule_grant_change_locked(capability, object, batch);
	cap_object_schedule_event_locked(object, batch);
}

static bool capability_drop_locked(struct capability* capability, struct cap_event_batch* batch) {
	struct capability* parent;
	struct capability* children;
	struct capability* child;
	struct capability* removed = NULL;

	if (!capability_is_published_locked(capability)) return false;

	parent = capability->parent;
	__atomic_store_n(&capability->removed, true, __ATOMIC_RELEASE);
	if (!capability_detach_locked(capability)) {
		__atomic_store_n(&capability->removed, false, __ATOMIC_RELEASE);
		return false;
	}

	if (id_table_remove(&capability_table, (id_table_id_t)capability->cap_id, (void**)&removed) != ID_TABLE_OK ||
			removed != capability) {
		capability->parent = parent;
		capability_attach_locked(capability);
		__atomic_store_n(&capability->removed, false, __ATOMIC_RELEASE);
		return false;
	}

	children = capability->first_child;
	capability->parent = NULL;
	capability->first_child = NULL;
	if (parent == NULL) {
		while (children != NULL) {
			child = children;
			children = children->next_sibling;
			child->parent = NULL;
			child->lifetime_only = false;
			child->next_sibling = NULL;
		}
	}
	else if (children != NULL) {
		child = children;
		for (;;) {
			child->parent = parent;
			/* Splicing must not turn a lifetime dependency into a delegation. */
			child->lifetime_only = child->lifetime_only || capability->lifetime_only;
			if (child->next_sibling == NULL) break;
			child = child->next_sibling;
		}
		child->next_sibling = parent->first_child;
		parent->first_child = children;
	}
	capability->next_sibling = NULL;
	capability_grant_removed_locked(capability, NULL, batch);
	cap_release(removed);
	return true;
}

static bool capability_remove_subtree_locked(
		struct capability* root, struct cap_object* unpublished_object, struct cap_event_batch* batch) {
	struct capability* current;
	bool success = true;

	if (!capability_is_published_locked(root)) return false;

	capability_set_subtree_removed_locked(root, true);
	if (!capability_detach_locked(root)) {
		capability_set_subtree_removed_locked(root, false);
		return false;
	}

	current = capability_subtree_first_leaf_locked(root);
	while (current != NULL) {
		struct capability* next = capability_subtree_postorder_next_locked(root, current);
		struct capability* removed = NULL;

		if (id_table_remove(&capability_table, (id_table_id_t)current->cap_id, (void**)&removed) != ID_TABLE_OK ||
				removed != current) {
			success = false;
		}
		else {
			capability_grant_removed_locked(current, unpublished_object, batch);
			current->parent = NULL;
			current->first_child = NULL;
			current->next_sibling = NULL;
			cap_release(removed);
		}
		current = next;
	}

	return success;
}

static void capability_remove_object_subtrees_locked(
		cap_object_id_t object_id, struct cap_object* unpublished_object, struct cap_event_batch* batch) {
	size_t cursor = 0u;

	for (;;) {
		struct capability* candidate = NULL;
		struct irq_state table_state = spinlock_lock_irqsave(&capability_table.lock);

		for (; cursor < id_table_extent_locked(&capability_table); cursor++) {
			struct capability* capability = id_table_lookup_index_locked(&capability_table, cursor);
			if (capability == NULL || capability->cap_object_id != object_id) continue;
			candidate = capability;
			cursor++;
			break;
		}
		spinlock_unlock_irqrestore(&capability_table.lock, table_state);
		if (candidate == NULL) return;
		(void)capability_remove_subtree_locked(candidate, unpublished_object, batch);
	}
}

static struct cap_object* cap_object_create_locked(uint64_t object_id, struct channel* endpoint,
		cap_kernel_handler_t handler, cap_kernel_process_cleanup_t process_cleanup, cap_kernel_destroy_t destroy,
		cap_object_event_handler_t event_handler, cap_kernel_grant_change_t grant_change) {
	struct cap_object* object = malloc(sizeof(*object));
	if (object == NULL) return NULL;
	if (!channel_retain(endpoint)) {
		free(object);
		return NULL;
	}

	object->cap_object_id = CAP_OBJECT_ID_INVALID;
	object->object_id = object_id;
	object->endpoint = endpoint;
	object->handler = handler;
	object->process_cleanup = process_cleanup;
	object->destroy = destroy;
	object->grant_change = grant_change;
	object->event_handler = event_handler;
	object->event_next = NULL;
	object->reference_count = 1u;
	object->grant_count = 0u;
	object->active_calls = 0u;
	object->event_pending = false;

	return object;
}

static struct cap_object* cap_object_find_locked(
		struct channel* endpoint, uint64_t object_id, cap_kernel_handler_t handler) {
	for (size_t i = 0; i < id_table_extent_locked(&cap_object_table); i++) {
		struct cap_object* obj = id_table_lookup_index_locked(&cap_object_table, i);
		if (obj == NULL || obj->object_id != object_id) continue;
		if (obj->endpoint != endpoint) continue;
		if (handler != NULL && obj->handler != handler) continue;
		return obj;
	}
	return NULL;
}

cap_object_id_t cap_object_create(uint64_t object_id, struct channel* endpoint, bool* out_created) {
	struct irq_state state;
	struct cap_object* object;

	if (out_created != NULL) *out_created = false;
	state = spinlock_lock_irqsave(&cap_object_table.lock);
	object = cap_object_find_locked(endpoint, object_id, NULL);
	if (object != NULL) {
		cap_object_id_t id = object->cap_object_id;
		spinlock_unlock_irqrestore(&cap_object_table.lock, state);
		return id;
	}
	spinlock_unlock_irqrestore(&cap_object_table.lock, state);

	object = cap_object_create_locked(object_id, endpoint, NULL, NULL, NULL, NULL, NULL);
	if (object == NULL) return CAP_OBJECT_ID_INVALID;
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);

	state = spinlock_lock_irqsave(&cap_object_table.lock);
	struct cap_object* existing = cap_object_find_locked(endpoint, object_id, NULL);
	cap_object_id_t result_id;
	if (existing != NULL) {
		result_id = existing->cap_object_id;
	}
	else {
		id_table_id_t id;
		if (id_table_alloc_locked(&cap_object_table, object, &id) != ID_TABLE_OK) {
			result_id = CAP_OBJECT_ID_INVALID;
		}
		else {
			object->cap_object_id = id;
			result_id = id;
			if (out_created != NULL) *out_created = true;
		}
	}
	spinlock_unlock_irqrestore(&cap_object_table.lock, state);

	cap_object_release(object);
	if (existing != NULL || result_id == CAP_OBJECT_ID_INVALID) cap_object_release(object);
	return result_id;
}

cap_object_id_t cap_object_create_kernel(uint64_t object_id, cap_kernel_handler_t handler, bool* out_created) {
	return cap_object_create_kernel_managed(object_id, handler, NULL, NULL, out_created);
}

cap_object_id_t cap_object_create_kernel_managed(uint64_t object_id, cap_kernel_handler_t handler,
		cap_kernel_process_cleanup_t process_cleanup, cap_kernel_destroy_t destroy, bool* out_created) {
	return cap_object_create_kernel_lifecycle(object_id, handler, process_cleanup, destroy, NULL, out_created);
}

cap_object_id_t cap_object_create_kernel_lifecycle(uint64_t object_id, cap_kernel_handler_t handler,
		cap_kernel_process_cleanup_t process_cleanup, cap_kernel_destroy_t destroy,
		cap_object_event_handler_t event_handler, bool* out_created) {
	return cap_object_create_kernel_observed(
			object_id, handler, process_cleanup, destroy, event_handler, NULL, out_created);
}

cap_object_id_t cap_object_create_kernel_observed(uint64_t object_id, cap_kernel_handler_t handler,
		cap_kernel_process_cleanup_t process_cleanup, cap_kernel_destroy_t destroy,
		cap_object_event_handler_t event_handler, cap_kernel_grant_change_t grant_change, bool* out_created) {
	struct irq_state state;
	struct cap_object* object;

	if (out_created != NULL) *out_created = false;
	if (handler == NULL) return CAP_OBJECT_ID_INVALID;

	state = spinlock_lock_irqsave(&cap_object_table.lock);
	object = cap_object_find_locked(NULL, object_id, handler);
	if (object != NULL) {
		cap_object_id_t id = object->cap_object_id;
		spinlock_unlock_irqrestore(&cap_object_table.lock, state);
		return id;
	}
	spinlock_unlock_irqrestore(&cap_object_table.lock, state);

	object = cap_object_create_locked(object_id, NULL, handler, process_cleanup, destroy, event_handler, grant_change);
	if (object == NULL) return CAP_OBJECT_ID_INVALID;
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);

	state = spinlock_lock_irqsave(&cap_object_table.lock);
	struct cap_object* existing = cap_object_find_locked(NULL, object_id, handler);
	cap_object_id_t result_id;
	if (existing != NULL) {
		result_id = existing->cap_object_id;
	}
	else {
		id_table_id_t id;
		if (id_table_alloc_locked(&cap_object_table, object, &id) != ID_TABLE_OK) {
			result_id = CAP_OBJECT_ID_INVALID;
		}
		else {
			object->cap_object_id = id;
			result_id = id;
			if (out_created != NULL) *out_created = true;
		}
	}
	spinlock_unlock_irqrestore(&cap_object_table.lock, state);

	cap_object_release(object);
	if (existing != NULL || result_id == CAP_OBJECT_ID_INVALID) cap_object_release(object);
	return result_id;
}

struct cap_object* cap_object_lookup(struct channel* endpoint, uint64_t object_id) {
	struct irq_state state;
	struct cap_object* object = NULL;

	state = spinlock_lock_irqsave(&cap_object_table.lock);
	for (size_t i = 0; i < id_table_extent_locked(&cap_object_table); i++) {
		struct cap_object* obj = id_table_lookup_index_locked(&cap_object_table, i);
		if (obj != NULL && obj->object_id == object_id && obj->endpoint == endpoint) {
			object = obj;
			break;
		}
	}
	spinlock_unlock_irqrestore(&cap_object_table.lock, state);

	return object;
}

static bool cap_object_retain_callback(void* value, void* context) {
	struct cap_object* object = value;
	(void)context;

	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);
	return true;
}

struct cap_object* cap_object_acquire(cap_object_id_t id) {
	if (id == CAP_OBJECT_ID_INVALID) return NULL;
	return id_table_lookup_retain(&cap_object_table, (id_table_id_t)id, cap_object_retain_callback, NULL);
}

void cap_object_release(struct cap_object* object) {
	uint64_t remaining;

	if (object == NULL) return;
	remaining = __atomic_sub_fetch(&object->reference_count, 1u, __ATOMIC_ACQ_REL);
	if (remaining != 0u) return;
	if (object->destroy != NULL) object->destroy(object->object_id);
	channel_release(object->endpoint);
	free(object);
}

bool cap_object_destroy_with_id(cap_object_id_t id) {
	struct irq_state topology_state;
	struct cap_object* object = NULL;
	struct cap_event_batch events = {0};

	if (id == CAP_OBJECT_ID_INVALID) return false;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	if (id_table_remove(&cap_object_table, (id_table_id_t)id, (void**)&object) != ID_TABLE_OK) {
		spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
		return false;
	}
	capability_remove_object_subtrees_locked(id, object, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);

	cap_object_dispatch_events(&events);
	cap_object_release(object);
	return true;
}

bool cap_object_destroy(struct cap_object* object) {
	if (object == NULL) return false;
	return cap_object_destroy_with_id(object->cap_object_id);
}

static bool cap_object_remove_if_unused_locked(
		struct cap_object* object, struct cap_object** out_removed, struct cap_event_batch* events) {
	struct cap_object* removed = NULL;

	if (object == NULL || !cap_object_zero_grants_eligible_locked(object)) return false;
	if (id_table_remove(&cap_object_table, object->cap_object_id, (void**)&removed) != ID_TABLE_OK || removed != object)
		hcf();
	capability_remove_object_subtrees_locked(object->cap_object_id, object, events);
	*out_removed = removed;
	return true;
}

bool cap_object_destroy_if_unused(struct cap_object* object) {
	struct cap_object* removed = NULL;
	struct cap_event_batch events = {0};
	struct irq_state state;

	if (object == NULL) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	bool success = cap_object_remove_if_unused_locked(object, &removed, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_dispatch_events(&events);
	cap_object_release(removed);
	return success;
}

bool cap_object_unpublish(struct channel* endpoint, uint64_t object_id) {
	struct cap_object* object = NULL;
	struct cap_event_batch events = {0};
	struct irq_state state;
	bool unpublished;
	if (endpoint == NULL) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	struct irq_state table_state = spinlock_lock_irqsave(&cap_object_table.lock);
	struct cap_object* candidate = cap_object_find_locked(endpoint, object_id, NULL);
	cap_object_id_t id = candidate == NULL ? CAP_OBJECT_ID_INVALID : candidate->cap_object_id;
	spinlock_unlock_irqrestore(&cap_object_table.lock, table_state);
	if (id != CAP_OBJECT_ID_INVALID && id_table_remove(&cap_object_table, id, (void**)&object) != ID_TABLE_OK)
		object = NULL;
	if (object != NULL) capability_remove_object_subtrees_locked(object->cap_object_id, object, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_dispatch_events(&events);
	unpublished = object != NULL;
	cap_object_release(object);
	return unpublished;
}

bool cap_object_unpublish_if_unused(struct channel* endpoint, uint64_t object_id) {
	struct cap_object* removed = NULL;
	struct cap_event_batch events = {0};
	struct irq_state state;
	bool unpublished;

	if (endpoint == NULL) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	struct irq_state table_state = spinlock_lock_irqsave(&cap_object_table.lock);
	struct cap_object* object = cap_object_find_locked(endpoint, object_id, NULL);
	spinlock_unlock_irqrestore(&cap_object_table.lock, table_state);
	unpublished = cap_object_remove_if_unused_locked(object, &removed, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_dispatch_events(&events);
	cap_object_release(removed);
	return unpublished;
}

void cap_object_unregister_endpoint(struct channel* endpoint) {
	cap_object_id_t ids[CAP_OBJECT_UNREGISTER_BATCH];
	size_t count;

	if (endpoint == NULL) return;
	do {
		struct irq_state state = spinlock_lock_irqsave(&cap_object_table.lock);
		count = 0u;
		for (size_t i = 0u; i < id_table_extent_locked(&cap_object_table) && count < CAP_OBJECT_UNREGISTER_BATCH; i++) {
			struct cap_object* object = id_table_lookup_index_locked(&cap_object_table, i);
			if (object == NULL || object->endpoint != endpoint) continue;
			ids[count++] = object->cap_object_id;
		}
		spinlock_unlock_irqrestore(&cap_object_table.lock, state);

		for (size_t i = 0u; i < count; i++) (void)cap_object_destroy_with_id(ids[i]);
	} while (count != 0u);
}

void cap_object_cleanup_for_process(process_id_t process) {
	if (process == PROCESS_PID_INVALID) return;
	for (;;) {
		size_t cursor = 0u;
		bool destroyed_any = false;

		for (;;) {
			struct cap_object* object = NULL;
			struct irq_state state = spinlock_lock_irqsave(&cap_object_table.lock);
			for (; cursor < id_table_extent_locked(&cap_object_table); cursor++) {
				struct cap_object* candidate = id_table_lookup_index_locked(&cap_object_table, cursor);
				if (candidate == NULL || candidate->process_cleanup == NULL) continue;
				(void)__atomic_add_fetch(&candidate->reference_count, 1u, __ATOMIC_RELAXED);
				object = candidate;
				cursor++;
				break;
			}
			spinlock_unlock_irqrestore(&cap_object_table.lock, state);
			if (object == NULL) break;

			cap_object_id_t id = object->cap_object_id;
			bool destroy = object->process_cleanup(object->object_id, process);
			cap_object_release(object);
			if (destroy && cap_object_destroy_with_id(id)) destroyed_any = true;
		}
		if (!destroyed_any) return;
	}
}

static struct capability* capability_create_locked(
		cap_object_id_t cap_object_id, process_id_t target, cap_rights_t rights, struct capability* parent) {
	struct capability* capability = malloc(sizeof(*capability));
	if (capability == NULL) return NULL;

	capability->cap_id = CAP_ID_INVALID;
	capability->cap_object_id = cap_object_id;
	capability->target = target;
	capability->rights = rights;
	capability->parent = parent;
	capability->lifetime_only = parent != NULL && parent->cap_object_id != cap_object_id;
	capability->first_child = NULL;
	capability->next_sibling = NULL;
	capability->grant_change_next = NULL;
	capability->grant_change_object = NULL;
	capability->grant_change_rights = 0u;
	capability->removed = true;
	capability->grant_change_removed = false;
	capability->grant_change_pending = false;
	capability->reference_count = 1u;

	return capability;
}

void cap_release(struct capability* capability) {
	if (capability == NULL) return;
	if (__atomic_sub_fetch(&capability->reference_count, 1u, __ATOMIC_ACQ_REL) != 0u) return;
	free(capability);
}

static bool capability_retain_callback(void* value, void* context) {
	struct capability* capability = value;
	uint64_t current;

	(void)context;
	if (__atomic_load_n(&capability->removed, __ATOMIC_ACQUIRE)) return false;
	current = __atomic_load_n(&capability->reference_count, __ATOMIC_ACQUIRE);
	for (;;) {
		if (current == 0u || current == UINT64_MAX) return false;
		if (__atomic_compare_exchange_n(
					&capability->reference_count, &current, current + 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			return true;
		}
	}
}

struct capability* cap_acquire(cap_id_t id) {
	if (id == CAP_ID_INVALID) return NULL;
	return id_table_lookup_retain(&capability_table, (id_table_id_t)id, capability_retain_callback, NULL);
}

cap_rights_t cap_rights(const struct capability* capability) {
	return capability == NULL ? 0u : __atomic_load_n(&capability->rights, __ATOMIC_ACQUIRE);
}

bool cap_is_removed(const struct capability* capability) {
	return capability == NULL || __atomic_load_n(&capability->removed, __ATOMIC_ACQUIRE);
}

bool cap_remove_rights(struct capability* capability, cap_rights_t rights) {
	struct irq_state state;
	cap_rights_t current;
	struct cap_event_batch events = {0};

	if (capability == NULL || rights == 0u) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	current = cap_rights(capability);
	if (cap_is_removed(capability) || (rights & ~current) != 0u) {
		spinlock_unlock_irqrestore(&capability_topology_lock, state);
		return false;
	}
	capability_remove_subtree_rights_locked(capability, rights, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_dispatch_events(&events);
	return true;
}

static cap_id_t capability_publish_locked(
		struct capability* capability, struct capability* parent, struct process** out_target) {
	id_table_id_t id;
	struct cap_object* object;
	struct process* target;
	struct irq_state target_state;
	cap_id_t result = CAP_ID_INVALID;

	if (out_target == NULL) return CAP_ID_INVALID;
	*out_target = NULL;
	if (capability == NULL || capability->cap_object_id == CAP_OBJECT_ID_INVALID ||
			capability->target == PROCESS_PID_INVALID)
		return CAP_ID_INVALID;

	target = process_acquire(capability->target);
	if (target == NULL) return CAP_ID_INVALID;
	*out_target = target;
	target_state = spinlock_lock_irqsave(&target->lock);
	if (target->state != PROCESS_STATE_NEW && target->state != PROCESS_STATE_RUNNING) goto out;

	capability->parent = parent;
	object = id_table_lookup(&cap_object_table, (id_table_id_t)capability->cap_object_id);
	if (object == NULL || (parent != NULL && !capability_is_published_locked(parent)) ||
			(parent != NULL && !capability->lifetime_only && (capability->rights & ~cap_rights(parent)) != 0u)) {
		goto out;
	}

	/* Reusing a grant ID could make a stale userspace handle name a new capability. */
	if (id_table_alloc_fresh(&capability_table, capability, &id) != ID_TABLE_OK) goto out;

	capability->cap_id = (cap_id_t)id;
	capability_attach_locked(capability);
	object->grant_count++;
	__atomic_store_n(&capability->removed, false, __ATOMIC_RELEASE);
	result = capability->cap_id;

out:
	spinlock_unlock_irqrestore(&target->lock, target_state);
	return result;
}

cap_id_t cap_create_for_object(
		struct cap_object* object, process_id_t target, cap_rights_t rights, struct capability* parent) {
	struct irq_state topology_state;
	struct capability* capability;
	struct process* target_process = NULL;
	cap_id_t result_id = CAP_ID_INVALID;

	if (object == NULL || target == PROCESS_PID_INVALID) return CAP_ID_INVALID;
	capability = capability_create_locked(object->cap_object_id, target, rights, parent);
	if (capability == NULL) return CAP_ID_INVALID;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	if (cap_object_is_published_locked(object))
		result_id = capability_publish_locked(capability, parent, &target_process);
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	process_release(target_process);

	if (result_id == CAP_ID_INVALID) cap_release(capability);
	return result_id;
}

cap_id_t cap_create(
		cap_object_id_t cap_object_id, process_id_t target, cap_rights_t rights, struct capability* parent) {
	struct cap_object* object = cap_object_acquire(cap_object_id);
	if (object == NULL) return CAP_ID_INVALID;
	cap_id_t result = cap_create_for_object(object, target, rights, parent);
	cap_object_release(object);
	return result;
}

cap_id_t cap_publish_create(process_id_t caller, struct capability* base, cap_object_id_t object_id,
		struct channel* endpoint, uint64_t provider_object_id, process_id_t target, cap_rights_t rights) {
	struct irq_state topology_state;
	struct capability* capability;
	struct cap_object* object;
	struct process* target_process = NULL;
	cap_id_t result_id = CAP_ID_INVALID;

	if ((base != NULL && object_id == base->cap_object_id) || target == PROCESS_PID_INVALID || endpoint == NULL)
		return CAP_ID_INVALID;
	object = cap_object_acquire(object_id);
	if (object == NULL) return CAP_ID_INVALID;
	capability = capability_create_locked(object_id, target, rights, base);
	if (capability == NULL) {
		cap_object_release(object);
		return CAP_ID_INVALID;
	}

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	if (cap_object_is_published_locked(object) && object->endpoint == endpoint &&
			object->object_id == provider_object_id && endpoint->owner_pid == caller &&
			(base == NULL || (cap_is_authorized_locked(caller, base, false) == CAP_OK &&
									 (cap_rights(base) & CAP_DERIVE) != 0u))) {
		result_id = capability_publish_locked(capability, base, &target_process);
	}
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	process_release(target_process);
	if (result_id == CAP_ID_INVALID) cap_release(capability);
	cap_object_release(object);
	return result_id;
}

cap_id_t cap_delegate_create(struct capability* source, process_id_t target, cap_rights_t rights, bool peer) {
	struct irq_state topology_state;
	struct capability* capability;
	struct capability* parent;
	struct cap_object* object;
	cap_rights_t source_rights;
	struct process* target_process = NULL;
	cap_id_t result_id = CAP_ID_INVALID;

	if (source == NULL || target == PROCESS_PID_INVALID) return CAP_ID_INVALID;

	object = cap_object_acquire(source->cap_object_id);
	if (object == NULL) return CAP_ID_INVALID;
	capability = capability_create_locked(source->cap_object_id, target, rights, NULL);
	if (capability == NULL) {
		cap_object_release(object);
		return CAP_ID_INVALID;
	}

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	if (!capability_is_published_locked(source)) goto out;

	source_rights = cap_rights(source);
	if ((rights & ~source_rights) != 0u || (source_rights & CAP_DELEGATE) == 0u ||
			(peer && (source_rights & CAP_DELEGATE_PEER) == 0u)) {
		goto out;
	}

	parent = peer ? source->parent : source;
	capability->lifetime_only = peer && parent != NULL && source->lifetime_only;
	result_id = capability_publish_locked(capability, parent, &target_process);

out:
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	process_release(target_process);
	if (result_id == CAP_ID_INVALID) cap_release(capability);
	cap_object_release(object);
	return result_id;
}

struct capability* cap_lookup(cap_id_t id) {
	if (id == CAP_ID_INVALID) return NULL;
	return (struct capability*)id_table_lookup(&capability_table, (id_table_id_t)id);
}

bool cap_destroy(struct capability* capability) {
	struct irq_state topology_state;
	bool removed;
	struct cap_event_batch events = {0};

	if (capability == NULL) return false;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	removed = capability_remove_subtree_locked(capability, NULL, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	cap_object_dispatch_events(&events);
	return removed;
}

static bool capability_is_direct_delegation_locked(struct capability* capability, process_id_t delegator) {
	struct capability* parent = capability->parent;
	return !capability->lifetime_only && parent != NULL && capability_is_published_locked(parent) &&
	       parent->target == delegator && (cap_rights(parent) & CAP_DELEGATE) != 0u;
}

static bool capability_provider_matches_locked(
		struct capability* capability, process_id_t target, cap_id_t reference_id) {
	struct capability* reference = id_table_lookup(&capability_table, (id_table_id_t)reference_id);
	if (reference == NULL || !capability_is_published_locked(reference) || reference->target != target) return false;
	struct cap_object* object = capability_object_locked(capability->cap_object_id, NULL);
	struct cap_object* expected = capability_object_locked(reference->cap_object_id, NULL);
	if (object == NULL || expected == NULL) return false;
	if (expected->endpoint != NULL) return object->endpoint == expected->endpoint;
	return object->endpoint == NULL && expected->handler != NULL && object->handler == expected->handler;
}

bool cap_validate_target(struct capability* capability, process_id_t target, cap_rights_t rights,
		process_id_t delegator, cap_id_t provider_cap) {
	struct irq_state state;
	bool valid;

	if (capability == NULL || target == PROCESS_PID_INVALID) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	valid = capability_is_published_locked(capability) && capability->target == target &&
	        cap_rights(capability) == rights &&
	        (delegator == PROCESS_PID_INVALID || capability_is_direct_delegation_locked(capability, delegator)) &&
	        (provider_cap == CAP_ID_INVALID || capability_provider_matches_locked(capability, target, provider_cap));
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return valid;
}

bool cap_revoke_direct_child(process_id_t delegator, struct capability* capability) {
	struct irq_state topology_state;
	struct cap_event_batch events = {0};
	bool removed = false;

	if (delegator == PROCESS_PID_INVALID || capability == NULL) return false;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	if (!capability_is_published_locked(capability) || !capability_is_direct_delegation_locked(capability, delegator))
		goto out;
	removed = capability_remove_subtree_locked(capability, NULL, &events);

out:
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	cap_object_dispatch_events(&events);
	return removed;
}

bool cap_destroy_by_id(cap_id_t id) {
	struct capability* capability;
	bool destroyed;

	if (id == CAP_ID_INVALID) return false;
	capability = cap_acquire(id);
	if (capability == NULL) return false;
	destroyed = cap_destroy(capability);
	cap_release(capability);
	return destroyed;
}

bool cap_drop(struct capability* capability) {
	struct irq_state topology_state;
	bool dropped;
	struct cap_event_batch events = {0};

	if (capability == NULL) return false;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	dropped = capability_drop_locked(capability, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	cap_object_dispatch_events(&events);
	return dropped;
}

void cap_drop_for_process(process_id_t target) {
	struct irq_state topology_state;
	struct cap_event_batch events = {0};

	if (target == PROCESS_PID_INVALID) return;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	for (;;) {
		struct capability* candidate = NULL;
		struct irq_state table_state = spinlock_lock_irqsave(&capability_table.lock);

		for (size_t i = 0u; i < id_table_extent_locked(&capability_table); i++) {
			struct capability* cap = id_table_lookup_index_locked(&capability_table, i);
			if (cap == NULL || cap->target != target) continue;
			candidate = cap;
			break;
		}
		spinlock_unlock_irqrestore(&capability_table.lock, table_state);
		if (candidate == NULL || !capability_drop_locked(candidate, &events)) break;
	}
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	cap_object_dispatch_events(&events);
}

bool cap_object_alive(struct capability* cap) {
	struct cap_object* object;

	if (cap == NULL) return false;
	object = cap_object_acquire(cap->cap_object_id);
	if (object == NULL) return false;
	cap_object_release(object);
	return true;
}

static enum cap_result cap_is_authorized_locked(process_id_t caller, struct capability* cap, bool full_revocation) {
	struct cap_object* object;
	struct capability* current;

	if (cap == NULL || caller == PROCESS_PID_INVALID) return CAP_INVALID_ARGUMENTS;
	if (!capability_is_published_locked(cap)) return CAP_NOT_FOUND;
	if (cap->target == caller) return CAP_OK;
	object = id_table_lookup(&cap_object_table, (id_table_id_t)cap->cap_object_id);
	if (object == NULL) return CAP_OBJECT_DESTROYED;
	if (object->endpoint != NULL && object->endpoint->owner_pid == caller) return CAP_OK;
	for (current = cap; current->parent != NULL; current = current->parent) {
		if (!full_revocation && current->lifetime_only) break;
		if (current->parent->target == caller) return CAP_OK;
	}
	return CAP_NOT_AUTHORIZED;
}

enum cap_result cap_is_authorized(process_id_t caller, struct capability* cap) {
	struct irq_state state = spinlock_lock_irqsave(&capability_topology_lock);
	enum cap_result result = cap_is_authorized_locked(caller, cap, false);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return result;
}

enum cap_result cap_is_authorized_for_revocation(process_id_t caller, struct capability* cap) {
	struct irq_state state = spinlock_lock_irqsave(&capability_topology_lock);
	enum cap_result result = cap_is_authorized_locked(caller, cap, true);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return result;
}

enum cap_result cap_object_acquire_for_use(process_id_t caller, cap_id_t capability_id, cap_rights_t required_rights,
		struct cap_object** out_object, cap_rights_t* out_rights) {
	struct capability* capability;
	struct cap_object* object;
	cap_rights_t rights;
	enum cap_result result;
	struct irq_state state;

	if (capability_id == CAP_ID_INVALID || caller == PROCESS_PID_INVALID || out_object == NULL)
		return CAP_INVALID_ARGUMENTS;
	*out_object = NULL;
	if (out_rights != NULL) *out_rights = 0u;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	capability = id_table_lookup(&capability_table, (id_table_id_t)capability_id);
	if (capability == NULL) {
		result = CAP_NOT_FOUND;
		goto out;
	}
	result = cap_is_authorized_locked(caller, capability, false);
	if (result != CAP_OK) goto out;
	rights = cap_rights(capability);
	if ((rights & required_rights) != required_rights) {
		result = CAP_RIGHTS_EXCEEDED;
		goto out;
	}
	object = id_table_lookup(&cap_object_table, (id_table_id_t)capability->cap_object_id);
	if (object == NULL) {
		result = CAP_OBJECT_DESTROYED;
		goto out;
	}
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);
	*out_object = object;
	if (out_rights != NULL) *out_rights = rights;
out:
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return result;
}

enum cap_result cap_object_begin_call(
		process_id_t caller, struct capability* capability, struct cap_object** out_object, cap_rights_t* out_rights) {
	struct cap_object* object;
	enum cap_result result;
	struct irq_state state;

	if (out_object == NULL) return CAP_INVALID_ARGUMENTS;
	*out_object = NULL;
	if (out_rights != NULL) *out_rights = 0u;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	result = cap_is_authorized_locked(caller, capability, false);
	if (result != CAP_OK) goto out;
	if ((cap_rights(capability) & CAP_CALL) == 0u) {
		result = CAP_NOT_AUTHORIZED;
		goto out;
	}
	object = id_table_lookup(&cap_object_table, (id_table_id_t)capability->cap_object_id);
	if (object == NULL) {
		result = CAP_OBJECT_DESTROYED;
		goto out;
	}
	(void)__atomic_add_fetch(&object->reference_count, 1u, __ATOMIC_RELAXED);
	object->active_calls++;
	*out_object = object;
	if (out_rights != NULL) *out_rights = cap_rights(capability);
out:
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return result;
}

void cap_object_end_call(struct cap_object* object) {
	struct cap_event_batch events = {0};
	struct irq_state state;

	if (object == NULL) return;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	if (object->active_calls == 0u) hcf();
	object->active_calls--;
	cap_object_schedule_event_locked(object, &events);
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_dispatch_events(&events);
	cap_object_release(object);
}

bool cap_object_prepare_zero_grants_event(struct cap_object* object, uint64_t* out_object_id) {
	bool prepared = false;
	struct irq_state state;

	if (object == NULL) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	if (object->event_pending && cap_object_zero_grants_eligible_locked(object)) {
		if (out_object_id != NULL) *out_object_id = object->object_id;
		prepared = true;
	}
	else {
		object->event_pending = false;
	}
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	if (!prepared) cap_object_release(object);
	return prepared;
}

bool cap_object_commit_zero_grants_event(struct cap_object* object) {
	bool committed;
	struct irq_state state;
	if (object == NULL) return false;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	if (!object->event_pending) hcf();
	committed = cap_object_zero_grants_eligible_locked(object);
	object->event_pending = false;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_release(object);
	return committed;
}

void cap_object_rollback_zero_grants_event(struct cap_object* object) {
	struct channel* endpoint = NULL;
	struct irq_state state;
	if (object == NULL) return;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	if (!object->event_pending) hcf();
	if (cap_object_zero_grants_eligible_locked(object)) endpoint = object->endpoint;
	else object->event_pending = false;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	if (endpoint != NULL && channel_enqueue_cap_event(endpoint, object)) return;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	object->event_pending = false;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_release(object);
}

void cap_object_discard_event(struct cap_object* object) {
	struct irq_state state;
	if (object == NULL) return;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	object->event_pending = false;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	cap_object_release(object);
}

size_t cap_object_grant_count(struct cap_object* object) {
	size_t count = 0u;
	struct irq_state state;
	if (object == NULL) return 0u;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	count = object->grant_count;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return count;
}

size_t cap_object_active_call_count(struct cap_object* object) {
	size_t count = 0u;
	struct irq_state state;
	if (object == NULL) return 0u;
	state = spinlock_lock_irqsave(&capability_topology_lock);
	count = object->active_calls;
	spinlock_unlock_irqrestore(&capability_topology_lock, state);
	return count;
}

enum cap_result cap_is_valid(struct capability* cap) {
	struct irq_state topology_state;
	enum cap_result result;

	if (cap == NULL) return CAP_INVALID_ARGUMENTS;

	topology_state = spinlock_lock_irqsave(&capability_topology_lock);
	result = cap_is_removed(cap) ? CAP_NOT_FOUND : CAP_OK;
	spinlock_unlock_irqrestore(&capability_topology_lock, topology_state);
	return result;
}

void capability_init(void) {
	spinlock_init_class(
			&capability_topology_lock, "capability_topology", SPINLOCK_ORDER_CAPABILITY, SPINLOCK_FLAG_IRQSAVE);
	id_table_init(&cap_object_table, "cap_object_table", CAP_ID_TABLE_MIN, CAP_ID_TABLE_MAX);
	id_table_init(&capability_table, "capability_table", CAP_ID_TABLE_MIN, CAP_ID_TABLE_MAX);
	cap_pending_call_init();
}

size_t capability_object_count(void) {
	return id_table_count(&cap_object_table);
}

size_t capability_count(void) {
	return id_table_count(&capability_table);
}
