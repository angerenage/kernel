# Threads and execution contexts

## Generic thread record

`thread_init_context()` in `core/threading/thread.c` initializes the scheduler-visible portion of a thread. It clamps base priority to `THREAD_PRIORITY_MIN..THREAD_PRIORITY_MAX`, initializes effective priority to the same value, creates join and park queues, and publishes `THREAD_STATE_NEW`.

The principal states are:

- `NEW`, initialized but not admitted to a run queue
- `READY`, queued or selected for execution
- `RUNNING`, current on one CPU
- `BLOCKED`, linked to a wait queue or the sleep queue
- `EXITING`, result published while its old kernel stack is still in use
- `ZOMBIE`, switched away and safe to reap
- `IDLE`, the permanent per-CPU idle descriptor

Flags separately record run-queue membership, detachment, cancellation state, a stored park permit, interruptibility, and wait interruption. `THREAD_FLAG_QUEUED` prevents duplicate insertion independently of the state field.

The architecture-neutral `struct thread_context` in `include/hal/cpu.h` stores an instruction pointer, stack pointer, sixteen architecture spill words, and aligned opaque FP or SIMD storage. Context switches eagerly save the outgoing floating-point state and restore the incoming state.

## Kernel threads

`kthread_spawn_internal()` in `core/threading/kthread.c` allocates a heap descriptor and a 16 KiB anonymous kernel mapping. The mapping has one guard granule below it, read-write permissions, and is fully prefaulted before the thread can run.

`thread_init()` asks `hal_cpu_thread_context_init()` to create an initial context for `thread_entry_bootstrap()`. On first dispatch the bootstrap completes deferred scheduler cleanup, enables interrupts, checks cancellation, calls the requested entry, and exits with code zero if the entry returns.

A joinable kernel thread retains its stack and descriptor after becoming a zombie. `kthread_join()` returns the exit code, then the caller must use `kthread_destroy()`. A detached kernel thread installs `kthread_reap_detached()` as its scheduler reap callback and releases its mapping and descriptor automatically after the switch away.

Stack mapping or prefault failure is returned from spawn and the partial mapping is removed. Automatic cleanup treats failure to unmap an established stack as fatal because the descriptor cannot be safely freed while its mapping ownership is unresolved.

## Userspace threads and stacks

`struct uthread` in `include/core/uthread.h` adds a reusable thread ID, process ownership, upcall state, reference counting, and three mappings:

- a 16 KiB prefaulted kernel stack used by exceptions, syscalls, and scheduler execution
- a user stack, 64 KiB by default, created lazily
- a 16 KiB lazy userspace upcall stack

Each stack mapping requests a guard granule below its usable range. User and upcall stack pages materialize through the ordinary fault and address-transfer paths described in [faults and address transfer](../memory/faults-and-transfers.md). Argument data is limited to 4096 bytes. `uthread_prepare()` copies it into aligned space below the initial user stack top with the address-transfer API.

The process address space owns the user-visible mappings. The kernel address space owns the kernel-stack mapping. `uthread_release_stacks()` removes all three before final descriptor release. Unmap failure is propagated during explicit deinitialization and is fatal in automatic detached cleanup.

## Initial userspace entry

`hal_userspace_thread_context_init()` creates the first kernel-side context with the kernel stack top, user entry, user stack, and argument pointer. The architecture entry stubs are:

- `x86_64_userspace_enter` in `platforms/pc_x86_64/hal/userspace.asm`
- `aarch64_userspace_enter` in `platforms/pc_aarch64/hal/userspace.asm`
- `riscv64_userspace_enter` in `platforms/pc_riscv64/hal/userspace.asm`
- `loongarch64_userspace_enter` in `platforms/pc_loongarch64/hal/userspace.asm`

Each initial context validates the entry with the same architecture instruction-address rule used for later frame redirection. Its stub first calls `sched_complete_context_switch()`, loads the architecture privilege-return state, places the argument in the first userspace argument register, and executes `iretq`, `eret`, `sret`, or `ertn`. x86 uses a synthetic interrupt-return frame. The other targets seed preserved registers that the entry stub copies into control registers.

The scheduler calls `hal_cpu_set_kernel_entry_stack()` whenever it selects a thread. This updates the architecture entry stack used by the next user-to-kernel transition. On x86, context switching also loads the process I/O-port bitmap.

## Returning from exceptions and syscalls

Architecture exception assembly builds a `struct hal_userspace_return_frame`. Before returning to user mode it calls `core_finalize_user_return()` in `core/user_return.c`. The function ignores null and kernel-mode frames. For a user frame it:

1. requires the current scheduler owner to be a userspace thread
2. exits the thread if deferred cancellation is actionable
3. reloads x86 process I/O-port permissions
4. attempts pending upcall delivery
5. terminates the process if the saved userspace upcall context is invalid

The interrupt handlers call `sched_handle_interrupt_exit()` before the assembly return path, so a timer or remote kick can switch threads without returning through a stale frame.

Syscall assembly uses the same user return frame. `syscall_dispatch_user_frame()` in `kernel/src/syscall/user_frame.c` normally writes a result into that frame. The upcall-return syscall can instead restore a previously saved complete user context. Architecture code recognizes user privilege before save, restore, or redirect, then validates the complete address, alignment, privilege, and control state at the final return boundary.

The HAL tests in `test/platform/x86_64/userspace_test.c`, `test/platform/x86_64/syscall_test.c`, `test/platform/userspace_entry_test.c`, and `test/platform/aarch64/exception_return_test.c` cover frame validation and initial contexts. `test/core/user_return_test.c` covers cancellation, upcall handling, and the final validation policy on the shared return path.
