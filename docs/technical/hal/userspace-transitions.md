# Userspace transitions and upcalls

## First userspace entry

`hal_userspace_thread_context_init()` is implemented in `platforms/pc_x86_64/hal/userspace.c`, `platforms/pc_aarch64/hal/userspace.c`, `platforms/pc_riscv64/hal/userspace.c`, and `platforms/pc_loongarch64/hal/userspace.c`. It creates a kernel scheduler context whose instruction pointer names an architecture userspace-entry stub. It requires nonzero kernel stack, user entry, and user stack addresses. AArch64, RISC-V, and LoongArch align the supplied kernel and user stack down to 16 bytes. x86 constructs a five-word IRET frame below the kernel stack top.

On first dispatch, the stubs in `platforms/pc_x86_64/hal/userspace.asm`, `platforms/pc_aarch64/hal/userspace.asm`, `platforms/pc_riscv64/hal/userspace.asm`, and `platforms/pc_loongarch64/hal/userspace.asm` call `sched_complete_context_switch()` before dropping privilege:

- x86 prepares TSS return state, places the argument in `rdi`, and executes `iretq` with user CS and SS selectors and RFLAGS `0x202`.
- AArch64 writes ELR, `SP_EL0`, and an EL0t SPSR, places the argument in `x0`, and executes `eret`.
- RISC-V writes `sepc`, clears SPP, sets SPIE, places the argument in `a0`, clears `tp`, and executes `sret`.
- LoongArch writes ERA and user privilege return state, places the argument in `$a0`, clears `$tp`, and executes `ertn`.

The initial AArch64 SPSR leaves IRQ and FIQ masks clear. The other platforms likewise establish an interruptible user return through their architecture state.

## User-frame recognition

`hal_userspace_frame_is_user()` answers only whether a native frame represents a return to user privilege:

- x86 requires the exact user CS and SS selectors.
- AArch64 requires SPSR mode EL0t.
- RISC-V requires SSTATUS.SPP to be clear.
- LoongArch requires PRMD.PPLV to be user privilege level 3.

This recognition check is the privilege predicate used before core return processing and context operations. It does not by itself prove that the complete frame is safe to restore. `hal_userspace_frame_valid()` separately validates the final instruction address, stack address, alignment, privilege state, and architecture control flags.

## Complete context save and restore

`struct hal_userspace_context` in `include/hal/userspace.h` reserves 320 bytes for an architecture integer frame followed by the aligned FP image. Each backend stores a magic value plus its native frame in the integer area and saves the live hardware FP or vector state.

Save requires a user frame. Restore requires both the destination frame and saved frame to pass the architecture user predicate, and requires the magic value. Restore loads FP state before replacing the destination frame. Validation completes before either operation, so failed validation modifies neither the destination frame nor live FP state.

This representation is used for upcalls. It is not the cooperative `struct thread_context` used by the scheduler.

## Redirecting a return frame

`hal_userspace_entry_valid()` defines the instruction-entry predicate shared by registration and frame redirection. `hal_userspace_frame_redirect()` changes the next user instruction, stack, and five argument registers. All implementations require a recognized user frame, a valid nonzero entry, a nonzero stack, and a 16-byte-aligned stack. Process mapping and executable permission checks remain a core responsibility because the HAL receives no address space.

AArch64 and LoongArch require four-byte instruction alignment. RISC-V requires two bytes when compressed instructions are enabled and four otherwise. These three backends clear the link or return-address register so an accidental handler return does not resume an unspecified address.

x86 subtracts one return-slot word from the aligned stack top to reproduce SysV function-entry alignment. It does not write a return address into user memory. It maps arguments to `rdi`, `rsi`, `rdx`, `rcx`, and `r8`, and clears the direction flag in the saved RFLAGS.

## Final return processing

Every ordinary exception return and x86 syscall return calls `core_finalize_user_return()` in `core/user_return.c` after interrupt-exit scheduling and architecture stack preparation.

The function ignores null frames and frames that do not represent user mode. For a user return it:

1. Requires the current scheduler owner to be a userspace thread with a process.
2. Exits the thread if deferred cancellation is actionable.
3. Reloads x86 process I/O-port permissions.
4. Calls `uthread_upcall_deliver()`.
5. Accepts idle, delivered, deferred, or dying-thread results.
6. Terminates the process if saved upcall context is invalid.
7. Treats impossible queue or state results as fatal kernel errors.
8. Validates the final native frame after any upcall delivery or context restoration.

Upcall delivery in `core/user_upcall.c` saves the interrupted complete user context, chooses the dedicated upcall stack, and redirects the return frame to the registered userspace handler. Further requests remain queued while an upcall is active. The upcall-return syscall restores the saved frame and FP state as described in [exceptions and syscalls](exceptions-and-syscalls.md#upcall-return-syscall).

Final validation requires the instruction address to lie within the configured process interval and the stack pointer to lie within that interval or at its exclusive end. Non-x86 instruction addresses follow their architecture alignment rule, and non-x86 stacks retain the 16-byte userspace ABI alignment. The architecture checks also enforce these control-state rules:

- x86 requires exact user selectors, the architecturally fixed RFLAGS bit, and only supported userspace RFLAGS.
- AArch64 requires EL0t, clear exception masks, and only defined userspace condition, branch-type, DIT, SSBS, and tag-check state.
- RISC-V rejects supervisor privilege, interrupt-enable, memory-access override, and reserved status state while preserving defined user, extension, and saved interrupt state.
- LoongArch requires user privilege, previous interrupt enable, and only defined PRMD state.

An invalid final frame terminates the current process with a privilege-protection exit before assembly restores any frame fields.

If cancellation or invalid context terminates the current thread, the return path does not resume that frame. Scheduler exit switches to another stack before reclaiming the thread.

## x86 syscall return classification

The x86 SYSCALL path calls `x86_64_classify_user_return()` after the common final validation. Its classification repeats the selector, address, and RFLAGS checks while choosing the hardware return instruction.

SYSRET is used only when saved RCX equals RIP, saved R11 equals RFLAGS, and the resume flag is clear. Otherwise a valid frame uses IRET so RCX, R11, or RF can be restored exactly. An invalid frame is converted to a general-protection process exception and then enters `hcf()` if termination unexpectedly returns.

Frame redirection normally changes RIP without changing RCX, so an upcall delivered on the x86 SYSCALL path selects IRET.

## Tests and validation limits

`test/platform/x86_64/userspace_test.c` covers frame recognition, entry validation, complete final-frame validation, context save and restore, redirection, stack shape, and direction-flag clearing. Native AArch64, RISC-V, and LoongArch builds use `test/platform/userspace_entry_test.c` for initial entry and final-frame control-state validation. `test/uthread/current.c` covers executable process-mapping validation. `test/platform/x86_64/syscall_test.c` covers final syscall-return classification. `test/platform/aarch64/exception_return_test.c` verifies the initial EL0 interrupt state. `test/core/user_return_test.c`, `test/core/user_upcall_test.c`, and `test/core/upcall_syscall_test.c` cover architecture-neutral cancellation, final validation, delivery, and restoration.
