# Exceptions and syscalls

## Native return frames

Each platform defines a complete integer and control frame in `platforms/pc_x86_64/hal/interrupts/frame.h`, `platforms/pc_aarch64/hal/interrupts/frame.h`, `platforms/pc_riscv64/hal/interrupts/frame.h`, or `platforms/pc_loongarch64/hal/interrupts/frame.h`:

- x86 `struct interrupt_frame` stores general registers, vector, error code, RIP, CS, and RFLAGS. A privilege-crossing `struct user_interrupt_frame` adds RSP and SS.
- AArch64 `struct exception_frame` stores `x0` through `x30`, vector slot, ESR, FAR, ELR, SPSR, and `SP_EL0`.
- RISC-V stores all integer registers plus `scause`, `sepc`, `stval`, and `sstatus`.
- LoongArch stores all 32 general registers plus ESTAT, ERA, BADV, and PRMD.

Static assertions in the C backends bind structure offsets and sizes to assembly constants. The frames do not contain FP or vector registers. That state remains live in hardware and is saved by the thread-switch or userspace-context APIs when required.

## Common exception flow

The entry stubs are `platforms/pc_x86_64/interrupts.asm`, `platforms/pc_aarch64/interrupts.asm`, `platforms/pc_riscv64/interrupts.asm`, and `platforms/pc_loongarch64/interrupts.asm`. They perform this sequence:

1. Select the interrupted kernel stack or the current thread's kernel entry stack.
2. Save a complete native frame.
3. Restore a usable kernel CPU-local pointer where user mode owns the ordinary thread-pointer register.
4. Call the platform `handle_exception()` or `x86_64_handle_interrupt()` dispatcher.
5. Call the platform interrupt-exit scheduler hook, which delegates to `sched_handle_interrupt_exit()`.
6. Run the platform prepare-return hook, which completes deferred scheduler cleanup and refreshes entry-stack state.
7. Call `core_finalize_user_return()` for cancellation, upcall delivery, and complete final-frame validation when the frame represents user mode.
8. Restore the validated frame and execute the architecture return instruction.

If interrupt-exit scheduling switches threads, the original handler remains suspended on its owner's kernel stack. The remaining return steps execute only when that thread is selected again.

x86 NMI is the exception to this return sequence. It uses a shared per-CPU IST stack and skips scheduling, stack preparation, and final user-return processing so a suspended context cannot remain on that stack.

External interrupts are dispatched to the active controller and core interrupt events. Synchronous faults are classified into `enum core_exception_kind` in `core/exception.c`. A handled userspace fault can materialize memory or terminate the process. An unhandled kernel fault or unexpected interrupt is recorded through `kernel_crash_begin()` and ends in the [kernel crash path](../kernel/diagnostics/index.md).

The platform dispatchers temporarily leave `cpu.trap_depth` before calling ordinary core page-fault or user-exception handling. If handling fails, they re-enter the tracked trap state before constructing the crash record.

## Stack selection by architecture

x86 hardware uses TSS `rsp0` when an interrupt crosses from user mode. NMI, double fault, and machine check use IST1. Kernel-origin interrupts remain on the interrupted stack.

AArch64 selects `SP_EL1` during local interrupt initialization. Lower-EL exceptions arrive there. Current-EL exceptions stay on the interrupted kernel stack.

RISC-V uses `sscratch` to point at a per-CPU entry-state record. User traps load its current `kernel_stack_top`. Supervisor traps preserve the interrupted stack. The record also saves temporary registers needed before the full frame exists.

LoongArch stores the current user-entry stack in privileged `SAVE1`. PRMD privilege bits select between that stack and the interrupted kernel stack. `SAVE4` retains the kernel CPU-local pointer.

## Syscall dispatch

All platforms normalize their ABI into `syscall_dispatch_user_frame()` in `kernel/src/syscall/user_frame.c`. The common function receives a native return frame, syscall number, six arguments, and a result pointer.

| Architecture | Number | Arguments | Result value and status |
| --- | --- | --- | --- |
| x86_64 | `rax` | `rdi`, `rsi`, `rdx`, `r10`, `r8`, `r9` | `rax`, `rdx` |
| AArch64 | `x8` | `x0` through `x5` | `x0`, `x1` |
| RISC-V | `a7` | `a0` through `a5` | `a0`, `a1` |
| LoongArch | `$a7` as GPR 11 | `$a0` through `$a5` | `$a0`, `$a1` |

AArch64 `svc`, RISC-V `ecall`, and LoongArch `syscall` enter through the ordinary exception vector. AArch64 hardware supplies the post-SVC ELR. RISC-V and LoongArch handlers advance `sepc` or ERA by four bytes after a normal result.

x86 supports both the user-callable vector `0x80` and the SYSCALL MSR entry. `x86_64_syscall_entry` saves the user RSP through `gs`, switches to `cpu.kernel_entry_stack_top`, and constructs the same 176-byte user frame used by interrupt handling. `IA32_FMASK` clears trap, interrupt, direction, and alignment-check flags before C code runs.

## Upcall-return syscall

Ordinary syscalls write value and status into the frame. `SYSCALL_UPCALL_RETURN` is different. The common dispatcher asks `uthread_upcall_restore()` to replace the complete native frame and live FP state. It returns `SYSCALL_FRAME_RESTORED`, which tells the platform handler not to overwrite restored argument or result registers.

Invalid saved upcall context terminates the process with `PROCESS_EXIT_SYSTEM_UPCALL_CONTEXT_INVALID`. Other protocol failures become syscall errors. See [userspace transitions and upcalls](userspace-transitions.md).

## Interrupt and exception nesting

`irq_save_disable()` records the local interrupt-enable bit and increments `cpu.irq_disable_depth`. `irq_restore()` decrements the counter and restores the saved state. Platform `irq_enabled()`, `irq_disable_local()`, and `irq_enable_local()` manipulate RFLAGS.IF, DAIF.I, SSTATUS.SIE, or CRMD.IE.

The architecture dispatchers increment `cpu.trap_depth` only for paths they classify as tracked trap context. External maskable IRQs, recoverable core fault handling, and syscalls run outside that state. x86 includes NMI in trap context, while AArch64 also treats non-IRQ vector classes according to its vector type. `irq_in_trap()` reports this narrow lock-safety state rather than every path entered through interrupt assembly.

## Tests

`test/platform/x86_64/syscall_test.c` covers normalized arguments, restored frames, SYSRET versus IRET selection, selectors, addresses, and RFLAGS. `test/platform/x86_64/userspace_test.c` and the native multi-architecture `test/platform/userspace_entry_test.c` cover final-frame address, alignment, privilege, and control-state validation. `test/platform/aarch64/exception_return_test.c` covers initial EL0 state and abort classification. `test/cpu/interrupts.c` covers saved interrupt state and exception nesting. Page-fault behavior is also tested through the address-space suites described in [faults and address transfer](../core/memory/faults-and-transfers.md).
