# Processes and ownership

## Process creation

`process_create_in_domain()` in `core/process.c` allocates the descriptor and name, initializes its lock, join queue, channel state, and userspace address space, then registers its PID and membership atomically with respect to domain closure. The table owns the initial reference. The new process is published in `PROCESS_STATE_NEW` with no threads. `process_create()` is the compatibility entry point that inherits the current domain or selects the root from kernel-only execution. See [process domains](process-domains.md).

Creation rolls back in reverse order. PID allocation failure or a closed domain destroys the address space and name. Address-space creation failure frees the descriptor. The process is not visible through `process_acquire()` until its PID and domain membership have been installed.

`struct process` contains a `parent` field, but `process_create()` does not assign it and no current process lifecycle code reads it. Supervised ownership instead uses an explicit guardian object.

Kernel syscall and capability entry points add grants around the same core object:

- `syscall_create_process()` in `kernel/src/syscall/process.c` creates process and address-space capabilities. Copyout or grant failure destroys the grants and process.
- `process_run_handler()` in `kernel/src/capability/process.c` starts the unique main thread.
- `process_spawn_thread_handler()` creates an additional joinable or detached thread.

A caller with read authority on a process can validate one named capability against that process. The operation reports only whether the grant is live, targets the process, and has exactly the supplied rights. It does not expose the represented object or metadata for grants belonging to unrelated processes.

The process capability handlers publish a thread capability before committing a joinable thread. If publication or scheduling fails, they destroy the grant and abort the prepared thread.

## Preparing and committing a thread

Thread start is deliberately split so a caller can publish related resources before execution begins.

1. `process_prepare_thread()` calls `uthread_prepare()`. The new descriptor has an ID, stacks, initial user context, and one owner reference, but is not in the process list and is not runnable.
2. For the main thread, `process_prepare_main_thread()` first sets `main_thread_starting` under `process.lock`. This admits only one concurrent claimant.
3. `process_commit_thread()` or `process_commit_main_thread()` calls `uthread_commit()`. Commit appends the descriptor to the process list, increments `thread_count`, moves a `NEW` process to `RUNNING`, and calls `sched_make_runnable()`.
4. If scheduler admission fails, commit removes the descriptor and restores the earlier process state where possible.
5. An uncommitted descriptor must be passed to the matching abort function. Abort requires `THREAD_STATE_NEW`, no run-queue membership, and no extra references.

`main_thread_starting` is cleared by either main-thread commit or abort. `test/process/concurrency.c` checks that simultaneous main-thread starts cannot both succeed. `test/uthread/rollback.c` and `test/process/creation.c` cover preparation and creation rollback.

## Process and thread ownership

The process list owns every committed `struct uthread`. `uthread.process`, `thread.owner_kind`, and `thread.owner` point back to that ownership. A userspace thread cannot be attached to a second process.

The PID table and temporary callers hold process references. `process_acquire()` uses retained ID-table lookup so removal cannot race the retain operation. `process_destroy()` removes the PID and drops table ownership. Actual storage release occurs in `process_finalize()` only after the last temporary reference is released.

Process-control capabilities use the PID as their kernel object ID. When the final grant disappears after all admitted calls finish, the capability layer acquires the process and destroys it if it is still `NEW`. This reclaims abandoned prepared processes and their address spaces. A `RUNNING` process is unaffected because dropping control is also used for detached execution.

A caller with manage authority can install itself as the process guardian once. The kernel creates a private guardian object with one hidden grant targeted at that caller. Destruction of the guardian process drops the grant and terminates the guarded process. Normal child teardown destroys the guardian object and its grant. This contract is separate from ordinary process-control grants, so detached and intentionally uncontrolled processes remain independent.

User-thread IDs have the same retained lookup pattern. `uthread_acquire()` fails once `dying` is set. Destruction marks the record dying before removing its reusable ID, which prevents a new retain from crossing unregister and final release.

`process.thread_count` is descriptor ownership accounting. A thread reaching `ZOMBIE` remains counted until `uthread_deinit()` removes it. `process_thread_count()` must not be interpreted as a live-thread count.

## Normal completion

The scheduler invokes the userspace thread reap callback only after publishing `THREAD_STATE_ZOMBIE`. `uthread_reap_callback()` reacquires the process by PID and calls `process_notify_thread_exit()`.

Under the process join-queue lock and `process.lock`, notification records the exiting thread's code unless the process is already exiting or a zombie. If every attached thread is now a zombie, `process_mark_zombie_if_complete_locked()` moves the process directly to `PROCESS_STATE_ZOMBIE`. Process joiners are then woken.

For a process that ends normally, each thread exit can replace `process.exit_code`. The last callback that completes the process therefore supplies the observable process code. This follows the current list and callback behavior and is not a separate main-thread rule.

## Explicit termination

`process_terminate()` retains the exact registered process and serializes the state update with the process join queue followed by `process.lock`.

1. It records the supplied process exit code and changes `NEW` or `RUNNING` to `EXITING`.
2. It cancels capability calls made by the process and calls being served by it through the cleanup functions in `core/capability.c`.
3. It collects other threads in bounded batches while retaining each descriptor, then requests deferred cancellation outside `process.lock`.
4. If the caller is a thread in the target process, it releases its process reference and calls `sched_exit_current()` with the supplied code.
5. If all attached threads were already scheduler-reap-safe, it publishes the process zombie state immediately.

Cancellation is cooperative. Termination does not forcibly remove a running thread from its stack or release locks on its behalf. A thread that never reaches a cancellation point can keep the process in `EXITING`.

## Join, detach, and destruction

`process_join()` rejects self-join, detached processes, and a second successful process join. It blocks on `process.join_wait_queue` until all attached threads are zombies, then sets `joined` and returns the recorded process code. The successful join does not itself remove the process. `process_join_destroy()` combines that claim with structural teardown. If teardown cannot finish, it restores join eligibility under the join-queue and process locks and leaves the output unchanged so the operation can be retried.

`process_detach()` sets a one-way flag that excludes future joins. A detached zombie is eligible for `process_reap_detached()`, which calls `process_destroy()` after checking that all descriptors are scheduler-reap-safe.

`process_destroy()` is the structural teardown operation. It requires no main-thread preparation in progress and requires every attached thread to be either a joinable `NEW` descriptor or a `ZOMBIE`. It deinitializes the threads, tears down x86 I/O-port state, cleans up objects provided by the process, removes the PID, drops process grants, and releases table ownership. Cached process capability objects, the address space, and channel state are destroyed at final reference release.

The process capability wait handler uses `process_join_destroy()`. It reports success only after both the wait and structural teardown finish.

Relevant tests include `test/process/lifecycle.c`, `test/process/threads.c`, `test/process/concurrency.c`, `test/uthread/lifecycle.c`, and the process syscall validation cases in `test/syscall/validation.c`. `test/kernel_capability/process.c` covers final-grant cleanup for an unstarted process, preservation of a running process, and exact target and rights validation.
