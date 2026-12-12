#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/process.h>
#include <core/address_space.h>
#include <core/capability.h>
#include <core/channel.h>
#include <core/thread.h>

struct cpu;
struct io_port_state;
struct process_domain;
struct uthread;

enum process_state {
	PROCESS_STATE_NEW = 0,
	PROCESS_STATE_RUNNING,
	PROCESS_STATE_EXITING,
	PROCESS_STATE_ZOMBIE,
};

enum process_result {
	PROCESS_OK = 0,
	PROCESS_INVALID_ARGUMENTS,
	PROCESS_NO_MEMORY,
	PROCESS_ADDRESS_SPACE_FAILED,
	PROCESS_PID_EXHAUSTED,
	PROCESS_THREAD_STACK_ALLOC_FAILED,
	PROCESS_THREAD_CONTEXT_UNSUPPORTED,
	PROCESS_THREAD_SCHEDULER_REJECTED,
	PROCESS_THREAD_ID_EXHAUSTED,
	PROCESS_DOMAIN_CLOSED,
};

enum process_join_result {
	PROCESS_JOIN_OK = 0,
	PROCESS_JOIN_INVALID_ARGUMENTS,
	PROCESS_JOIN_SELF,
	PROCESS_JOIN_DETACHED,
	PROCESS_JOIN_ALREADY_JOINED,
	PROCESS_JOIN_WAIT_FAILED,
	PROCESS_JOIN_DESTROY_FAILED,
};

enum process_detach_result {
	PROCESS_DETACH_OK = 0,
	PROCESS_DETACH_INVALID_ARGUMENTS,
	PROCESS_DETACH_ALREADY_DETACHED,
	PROCESS_DETACH_ALREADY_JOINED,
};

enum process_thread_join_result {
	PROCESS_THREAD_JOIN_OK = 0,
	PROCESS_THREAD_JOIN_INVALID_ARGUMENTS,
	PROCESS_THREAD_JOIN_FOREIGN_THREAD,
	PROCESS_THREAD_JOIN_SELF,
	PROCESS_THREAD_JOIN_DETACHED,
	PROCESS_THREAD_JOIN_ALREADY_JOINED,
	PROCESS_THREAD_JOIN_WAIT_FAILED,
	PROCESS_THREAD_JOIN_RECLAIM_FAILED,
};

enum process_thread_detach_result {
	PROCESS_THREAD_DETACH_OK = 0,
	PROCESS_THREAD_DETACH_INVALID_ARGUMENTS,
	PROCESS_THREAD_DETACH_FOREIGN_THREAD,
	PROCESS_THREAD_DETACH_ALREADY_DETACHED,
	PROCESS_THREAD_DETACH_ALREADY_TERMINATED,
	PROCESS_THREAD_DETACH_FAILED,
};

enum process_thread_cancel_result {
	PROCESS_THREAD_CANCEL_OK = 0,
	PROCESS_THREAD_CANCEL_INVALID_ARGUMENTS,
	PROCESS_THREAD_CANCEL_FOREIGN_THREAD,
	PROCESS_THREAD_CANCEL_ALREADY_TERMINATED,
	PROCESS_THREAD_CANCEL_FAILED,
};

enum process_thread_spawn_result {
	PROCESS_THREAD_SPAWN_OK = 0,
	PROCESS_THREAD_SPAWN_INVALID_ARGUMENTS,
	PROCESS_THREAD_SPAWN_NO_MEMORY,
	PROCESS_THREAD_SPAWN_STACK_ALLOC_FAILED,
	PROCESS_THREAD_SPAWN_CONTEXT_UNSUPPORTED,
	PROCESS_THREAD_SPAWN_SCHEDULER_REJECTED,
	PROCESS_THREAD_SPAWN_ID_EXHAUSTED,
};

struct process_spawn_params {
	const char* name;
	uintptr_t user_entry;
	const void* arg_data;
	size_t arg_size;
	size_t user_stack_size;
	struct cpu* preferred_cpu;
};

struct process_thread_params {
	const char* name;
	uintptr_t user_entry;
	const void* arg_data;
	size_t arg_size;
	size_t user_stack_size;
	struct cpu* preferred_cpu;
	bool detached;
};

/* Aggregate state of one process: its address space, threads, and lifecycle bookkeeping. */
struct process {
	process_id_t pid;
	/* Monotonic identity used to keep reused PIDs separate in traces. */
	uint64_t trace_id;
	/* Immutable domain, pinned until process finalization. Remaining fields are domain-lock protected. */
	struct process_domain* domain;
	struct process* domain_next;
	bool domain_live;
	bool domain_termination_requested;
	/* Private link owned by the termination dispatcher after claiming this process. */
	struct process* domain_termination_next;
	const char* name;
	enum process_state state;
	/* Exit code produced when the process terminates. */
	uintptr_t exit_code;
	size_t thread_count;
	/* Parent process that created this one, or NULL for the initial process. */
	struct process* parent;
	struct uthread* main_thread;
	/* Singly-linked list of all userspace threads, head and tail. */
	struct uthread* thread_head;
	struct uthread* thread_tail;
	/* Wait queue for threads blocking on process join. */
	struct thread_wait_queue join_wait_queue;
	/* Channel state for capability-based IPC. */
	struct process_channel_state channel_state;
	/* User-mode address space for this process. */
	struct address_space address_space;
#if defined(PLATFORM_PC_X86_64) || defined(IO_PORT_TEST)
	/* NULL means that every I/O port is denied. */
	struct io_port_state* io_port_state;
#endif
	struct spinlock lock;
	/* When true, the process cannot be joined anymore. */
	bool detached;
	/* When true, some thread has successfully joined this process. */
	bool joined;
	/* Serializes creation of the unique initial thread. */
	bool main_thread_starting;
	/* Lazily-created cap_object id for this process; CAP_OBJECT_ID_INVALID until one is created. */
	cap_object_id_t cap_object_id;
	/* Lazily-created cap_object id for this process' address space. */
	cap_object_id_t address_space_cap_object_id;
	/* Kernel guardian object whose hidden grant is targeted at the supervising process. */
	cap_object_id_t guardian_cap_object_id;
	/* Table ownership and temporary users hold references; final teardown occurs when the last one is released. */
	uint64_t reference_count;
};

/* Prepare a process thread without attaching it to the process or making it runnable. */
enum process_thread_spawn_result process_prepare_thread(
		struct process* process, struct uthread** out_thread, const struct process_thread_params* params);

/* Attach and schedule a thread returned by process_prepare_thread(). */
enum process_thread_spawn_result process_commit_thread(struct process* process, struct uthread* thread);

/* Destroy a thread returned by process_prepare_thread() before it is committed. */
bool process_abort_thread(struct process* process, struct uthread* thread);

/* Allocate and queue a userspace thread. out_thread remains NULL for detached threads. */
enum process_thread_spawn_result process_spawn_thread(
		struct process* process, struct uthread** out_thread, const struct process_thread_params* params);

/* Reserve and prepare the unique initial thread without attaching or scheduling it. */
enum process_thread_spawn_result process_prepare_main_thread(
		struct process* process, struct uthread** out_thread, const struct process_thread_params* params);

/* Attach and schedule a main thread returned by process_prepare_main_thread(). */
enum process_thread_spawn_result process_commit_main_thread(struct process* process, struct uthread* thread);

/* Destroy a main thread returned by process_prepare_main_thread() before it is committed. */
bool process_abort_main_thread(struct process* process, struct uthread* thread);

/* Queue the initial userspace thread for a newly-created process. */
enum process_thread_spawn_result process_start_main_thread(
		struct process* process, struct uthread** out_thread, const struct process_thread_params* params);

/* Block until thread exits, publish its exit code, and reclaim its process-owned resources. */
enum process_thread_join_result process_join_thread(
		struct process* process, struct uthread* thread, uintptr_t* out_exit_code);

/* Mark a process thread detached so it is reclaimed by the user-thread reaper after exit. */
enum process_thread_detach_result process_detach_thread(struct process* process, struct uthread* thread);

/* Request deferred cancellation of a process thread. */
enum process_thread_cancel_result process_cancel_thread(struct process* process, struct uthread* thread);

/* Allocate a process in the given domain, without starting it. */
enum process_result process_create(struct process** out_process, const char* name, struct process_domain* domain);

/* Block until process exits, then publish its process exit code. */
enum process_join_result process_join(struct process* process, uintptr_t* out_exit_code);

/* Join and destroy a zombie process, restoring join eligibility when destruction cannot finish. */
enum process_join_result process_join_destroy(struct process* process, uintptr_t* out_exit_code);

/* Mark process as detached so it can no longer be joined. A detached zombie may be reaped before this returns. */
enum process_detach_result process_detach(struct process* process);

/*
 * Request termination of all threads in process and publish the process exit code.
 * If termination completes an already-detached process, it may be reaped before this returns.
 */
bool process_terminate(struct process* process, uintptr_t exit_code);

/* Request deferred termination, including the current thread, without exiting the caller in this function. */
bool process_request_termination(struct process* process, uintptr_t exit_code);

/* Unregister a process and release table ownership. Final teardown waits for acquired references. */
bool process_destroy(struct process* process);

/* Return a process PID, or PROCESS_PID_INVALID for NULL. */
process_id_t process_pid(const struct process* process);

/* Return the process registered for pid as a borrowed pointer requiring external lifetime synchronization. */
struct process* process_lookup(process_id_t pid);

/* Acquire the process registered for pid so its storage and owned resources remain valid until process_release(). */
struct process* process_acquire(process_id_t pid);

/* Release a process reference returned by process_acquire(). */
void process_release(struct process* process);

/* Destroy a detached zombie process once all of its threads are scheduler-reap-safe. The caller must hold a process
 *
 * reference for the duration of this call. */
bool process_reap_detached(struct process* process);

/* Return the number of registered processes. */
size_t process_count(void);

/* Return the mutable user address space owned by process. */
struct address_space* process_address_space(struct process* process);

/* Return the main userspace thread for process, or NULL. */
struct uthread* process_main_thread(struct process* process);

/* Return the current process state. */
enum process_state process_get_state(struct process* process);

/* Return the number of threads currently attached to process. */
size_t process_thread_count(struct process* process);

/* Return the process owned by the current userspace thread, or NULL. */
struct process* process_current(void);

/* Update process lifecycle after one of its scheduler threads exits. */
void process_notify_thread_exit(struct process* process, struct thread* thread, uintptr_t exit_code);

/* Return the lazily-allocated cap_object id cached on this process, or CAP_OBJECT_ID_INVALID when none has been
 * created. */
cap_object_id_t process_cap_object_id(const struct process* process);

/* Publish a cap_object id on the process. Pass CAP_OBJECT_ID_INVALID to clear the slot. */
void process_set_cap_object_id(struct process* process, cap_object_id_t id);

/* Destroy the lazily-created cap_object for this process if one is cached and reset the slot. Returns true when
 * destroyed. */
bool process_destroy_cap_object(struct process* process);

/* Return the guardian object's ID or CAP_OBJECT_ID_INVALID when the process has no guardian. */
cap_object_id_t process_guardian_cap_object_id(const struct process* process);

/* Install the guardian object ID only when the slot is empty. */
bool process_set_guardian_cap_object_id(struct process* process, cap_object_id_t id);

/* Destroy and clear the guardian object, revoking its hidden grant. */
bool process_destroy_guardian_cap_object(struct process* process);

/* Return the lazily-allocated cap_object id for the process address space. */
cap_object_id_t process_address_space_cap_object_id(const struct process* process);

/* Publish an address-space cap_object id on the process. */
void process_set_address_space_cap_object_id(struct process* process, cap_object_id_t id);

/* Destroy the lazily-created address-space cap_object and reset its slot. */
bool process_destroy_address_space_cap_object(struct process* process);
