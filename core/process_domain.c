#include <libc/stdlib.h>
#include <libc/string.h>

#include <core/id_table.h>
#include <core/process.h>
#include <core/process_domain.h>
#include <core/sched.h>
#include <core/spinlock.h>

struct process_domain {
	process_domain_id_t id;
	struct process_domain* parent;
	struct process_domain* first_child;
	struct process_domain* next_sibling;
	struct process* first_process;
	enum process_domain_state state;
	uintptr_t exit_code;
	size_t process_count;
	size_t child_count;
	size_t live_process_count;
	uint64_t reference_count;
};

/* All topology, membership, counters and domain references are protected by this lock.
 * Never enter the scheduler, process termination or process finalization with it held. */
static struct spinlock domain_lock =
		SPINLOCK_INIT_CLASS("process_domain", SPINLOCK_ORDER_PROCESS_DOMAIN, SPINLOCK_FLAG_IRQSAVE);
static struct thread_wait_queue domain_wait_queue = {
	.lock = SPINLOCK_INIT_CLASS("process_domain_wait", SPINLOCK_ORDER_SCHED, SPINLOCK_FLAG_IRQSAVE),
};
static struct process_domain root = {.id = 1u, .state = PROCESS_DOMAIN_ACTIVE};
static process_domain_id_t next_domain_id = 2u;

static bool domain_retain_locked(struct process_domain* domain) {
	if (domain == NULL) return false;
	if (domain == &root) return true;
	if (domain->reference_count == UINT64_MAX) return false;
	domain->reference_count++;
	return true;
}

static void domain_collect_locked(struct process_domain* domain) {
	while (domain != NULL && domain != &root && domain->reference_count == 0u && domain->first_process == NULL &&
			domain->first_child == NULL) {
		struct process_domain* parent = domain->parent;
		struct process_domain** link = &parent->first_child;
		while (*link != domain) link = &(*link)->next_sibling;
		*link = domain->next_sibling;
		parent->child_count--;
		free(domain);
		domain = parent;
	}
}

struct process_domain* process_domain_root(void) {
	return &root;
}

struct process_domain* process_domain_create(struct process_domain* parent) {
	struct process_domain* domain;
	struct irq_state state;

	if (parent == NULL) return NULL;
	domain = malloc(sizeof(*domain));
	if (domain == NULL) return NULL;
	memset(domain, 0, sizeof(*domain));
	state = spinlock_lock_irqsave(&domain_lock);
	if (parent->state != PROCESS_DOMAIN_ACTIVE || next_domain_id == PROCESS_DOMAIN_ID_INVALID ||
			parent->child_count == SIZE_MAX) {
		spinlock_unlock_irqrestore(&domain_lock, state);
		free(domain);
		return NULL;
	}
	domain->id = next_domain_id++;
	domain->parent = parent;
	domain->state = PROCESS_DOMAIN_ACTIVE;
	domain->reference_count = 1u;
	domain->next_sibling = parent->first_child;
	parent->first_child = domain;
	parent->child_count++;
	spinlock_unlock_irqrestore(&domain_lock, state);
	return domain;
}

bool process_domain_retain(struct process_domain* domain) {
	struct irq_state state = spinlock_lock_irqsave(&domain_lock);
	bool retained = domain_retain_locked(domain);
	spinlock_unlock_irqrestore(&domain_lock, state);
	return retained;
}

void process_domain_release(struct process_domain* domain) {
	struct irq_state state;

	if (domain == NULL || domain == &root) return;
	state = spinlock_lock_irqsave(&domain_lock);
	domain->reference_count--;
	domain_collect_locked(domain);
	spinlock_unlock_irqrestore(&domain_lock, state);
}

struct process_domain* process_domain_acquire_child(struct process_domain* parent, process_domain_id_t id) {
	struct irq_state state;
	struct process_domain* child;

	if (parent == NULL || id == PROCESS_DOMAIN_ID_INVALID) return NULL;
	state = spinlock_lock_irqsave(&domain_lock);
	for (child = parent->first_child; child != NULL; child = child->next_sibling) {
		if (child->id == id) {
			if (!domain_retain_locked(child)) child = NULL;
			break;
		}
	}
	spinlock_unlock_irqrestore(&domain_lock, state);
	return child;
}

struct process_domain* process_domain_of(const struct process* process) {
	return process == NULL ? NULL : process->domain;
}

static void domain_info_locked(const struct process_domain* domain, struct process_domain_info* out) {
	*out = (struct process_domain_info){
		.id = domain->id,
		.parent_id = domain->parent == NULL ? PROCESS_DOMAIN_ID_INVALID : domain->parent->id,
		.state = domain->state,
		.process_count = domain->process_count,
		.child_count = domain->child_count,
		.live_process_count = domain->live_process_count,
	};
}

bool process_domain_get_info(struct process_domain* domain, struct process_domain_info* out) {
	struct irq_state state;

	if (domain == NULL || out == NULL) return false;
	state = spinlock_lock_irqsave(&domain_lock);
	domain_info_locked(domain, out);
	spinlock_unlock_irqrestore(&domain_lock, state);
	return true;
}

static struct process_domain* domain_next_locked(struct process_domain* boundary, struct process_domain* current) {
	if (current->first_child != NULL) return current->first_child;
	while (current != boundary) {
		if (current->next_sibling != NULL) return current->next_sibling;
		current = current->parent;
	}
	return NULL;
}

size_t process_domain_list_children(struct process_domain* domain, bool recursive, size_t offset,
		struct process_domain_info* out, size_t capacity) {
	struct irq_state state;
	size_t count = 0u;

	if (domain == NULL || out == NULL || capacity == 0u) return 0u;
	state = spinlock_lock_irqsave(&domain_lock);
	for (struct process_domain* child = domain->first_child; child != NULL && count < capacity;
			child = recursive ? domain_next_locked(domain, child) : child->next_sibling) {
		if (offset != 0u) offset--;
		else domain_info_locked(child, &out[count++]);
	}
	spinlock_unlock_irqrestore(&domain_lock, state);
	return count;
}

size_t process_domain_list_processes(struct process_domain* domain, bool recursive, size_t offset,
		struct process_domain_process_info* out, size_t capacity) {
	struct irq_state state;
	size_t count = 0u;

	if (domain == NULL || out == NULL || capacity == 0u) return 0u;
	state = spinlock_lock_irqsave(&domain_lock);
	for (struct process_domain* current = domain; current != NULL && count < capacity;
			current = recursive ? domain_next_locked(domain, current) : NULL) {
		for (struct process* process = current->first_process; process != NULL && count < capacity;
				process = process->domain_next) {
			if (offset != 0u) offset--;
			else
				out[count++] = (struct process_domain_process_info){
					.pid = process->pid, .trace_id = process->trace_id, .domain_id = current->id
				};
		}
	}
	spinlock_unlock_irqrestore(&domain_lock, state);
	return count;
}

enum process_result process_domain_register_process(
		struct process_domain* domain, struct process* process, struct id_table* table) {
	struct irq_state state;
	struct irq_state table_state;
	id_table_id_t pid;
	enum id_table_result result;
	enum process_result failure = PROCESS_NO_MEMORY;

	state = spinlock_lock_irqsave(&domain_lock);
	if (domain->state != PROCESS_DOMAIN_ACTIVE) {
		failure = PROCESS_DOMAIN_CLOSED;
		goto failed;
	}
	if (domain->process_count == SIZE_MAX) goto failed;
	for (struct process_domain* cursor = domain; cursor != NULL; cursor = cursor->parent) {
		if (cursor->live_process_count == SIZE_MAX) goto failed;
	}
	if (!domain_retain_locked(domain)) goto failed;

	table_state = spinlock_lock_irqsave(&table->lock);
	result = id_table_alloc_locked(table, process, &pid);
	if (result != ID_TABLE_OK) {
		spinlock_unlock_irqrestore(&table->lock, table_state);
		if (domain != &root) domain->reference_count--;
		failure = result == ID_TABLE_NO_MEMORY ? PROCESS_NO_MEMORY : PROCESS_PID_EXHAUSTED;
		goto failed;
	}
	process->pid = pid;
	process->domain = domain;
	process->domain_next = domain->first_process;
	process->domain_live = true;
	domain->first_process = process;
	domain->process_count++;
	for (struct process_domain* cursor = domain; cursor != NULL; cursor = cursor->parent) {
		cursor->live_process_count++;
	}
	spinlock_unlock_irqrestore(&table->lock, table_state);
	spinlock_unlock_irqrestore(&domain_lock, state);
	return PROCESS_OK;

failed:
	spinlock_unlock_irqrestore(&domain_lock, state);
	return failure;
}

/* Idempotent: a zombie notification and process unregister may race. */
static bool domain_process_exited_locked(struct process* process) {
	bool wake = false;

	if (!process->domain_live) return false;
	process->domain_live = false;
	for (struct process_domain* cursor = process->domain; cursor != NULL; cursor = cursor->parent) {
		cursor->live_process_count--;
		if (cursor->state == PROCESS_DOMAIN_TERMINATING && cursor->live_process_count == 0u) {
			cursor->state = PROCESS_DOMAIN_TERMINATED;
			wake = true;
		}
	}
	return wake;
}

void process_domain_process_exited(struct process* process) {
	struct irq_state state = spinlock_lock_irqsave(&domain_lock);
	bool wake = domain_process_exited_locked(process);
	spinlock_unlock_irqrestore(&domain_lock, state);
	if (wake) (void)sched_wake_all(&domain_wait_queue);
}

bool process_domain_unregister_process(struct process* process, struct id_table* table) {
	struct irq_state state;
	struct process** link;
	bool wake;

	state = spinlock_lock_irqsave(&domain_lock);
	if (id_table_lookup(table, process->pid) != process) {
		spinlock_unlock_irqrestore(&domain_lock, state);
		return false;
	}
	link = &process->domain->first_process;
	while (*link != NULL && *link != process) link = &(*link)->domain_next;
	if (*link == NULL || id_table_remove(table, process->pid, NULL) != ID_TABLE_OK) {
		spinlock_unlock_irqrestore(&domain_lock, state);
		return false;
	}
	*link = process->domain_next;
	process->domain_next = NULL;
	process->domain->process_count--;
	wake = domain_process_exited_locked(process);
	spinlock_unlock_irqrestore(&domain_lock, state);
	if (wake) (void)sched_wake_all(&domain_wait_queue);
	return true;
}

bool process_domain_terminate(struct process_domain* domain, uintptr_t exit_code) {
	struct irq_state state;
	struct process* pending = NULL;
	bool wake = false;
	bool success = true;

	if (domain == NULL) return false;
	state = spinlock_lock_irqsave(&domain_lock);
	for (struct process_domain* cursor = domain; cursor != NULL; cursor = domain_next_locked(domain, cursor)) {
		if (cursor->state == PROCESS_DOMAIN_ACTIVE) {
			cursor->exit_code = exit_code;
			cursor->state = cursor->live_process_count == 0u ? PROCESS_DOMAIN_TERMINATED : PROCESS_DOMAIN_TERMINATING;
			if (cursor->state == PROCESS_DOMAIN_TERMINATED) wake = true;
		}
		for (struct process* p = cursor->first_process; p != NULL; p = p->domain_next) {
			if (!p->domain_live || p->domain_termination_requested) continue;
			if (process_acquire(p->pid) == NULL) {
				/* A failed retain leaves this member available for a later termination request. */
				success = false;
				continue;
			}
			p->domain_termination_requested = true;
			p->domain_termination_next = pending;
			pending = p;
		}
	}
	spinlock_unlock_irqrestore(&domain_lock, state);
	if (wake) (void)sched_wake_all(&domain_wait_queue);

	while (pending != NULL) {
		struct process* target = pending;
		pending = target->domain_termination_next;
		target->domain_termination_next = NULL;
		(void)process_request_termination(target, target->domain->exit_code);
		process_release(target);
	}
	return success;
}

bool process_domain_wait(struct process_domain* domain) {
	struct process* current = process_current();
	struct process_domain* member = process_domain_of(current);

	if (domain == NULL) return false;
	for (; member != NULL; member = member->parent) {
		if (member == domain) return false;
	}
	for (;;) {
		struct irq_state wait_state = spinlock_lock_irqsave(&domain_wait_queue.lock);
		struct irq_state state = spinlock_lock_irqsave(&domain_lock);
		bool terminated = domain->state == PROCESS_DOMAIN_TERMINATED;
		spinlock_unlock_irqrestore(&domain_lock, state);
		if (terminated) {
			spinlock_unlock_irqrestore(&domain_wait_queue.lock, wait_state);
			return true;
		}
		if (!sched_block_current_locked(&domain_wait_queue, THREAD_BLOCK_JOIN, wait_state)) return false;
	}
}
