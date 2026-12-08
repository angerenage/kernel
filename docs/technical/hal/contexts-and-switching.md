# Thread contexts and context switching

## Shared context contract

`struct thread_context` in `include/hal/cpu.h` contains an instruction pointer, stack pointer, sixteen architecture-owned spill words, and one aligned `struct hal_cpu_fp_context`. Core code owns the record but does not interpret spill slots.

The integer portion is a cooperative kernel context. It preserves the registers required by the platform ABI across a C call, not a complete interrupt frame. Volatile state is already owned by the active C or exception stack. Complete userspace state is represented separately by the native return frames described in [exceptions and syscalls](exceptions-and-syscalls.md).

`hal_cpu_thread_context_init()` rejects null records, empty stacks, and a zero entry address. It aligns the initial stack down to 16 bytes and creates a context that first enters an assembly trampoline. The trampoline moves `entry_arg` into the first C argument register and jumps to `entry_pc`.

## Saved integer state

The architecture assembly in `platforms/pc_x86_64/thread.asm`, `platforms/pc_aarch64/thread.asm`, `platforms/pc_riscv64/thread.asm`, and `platforms/pc_loongarch64/thread.asm` saves:

| Architecture | Preserved integer state | Initial entry carrier |
| --- | --- | --- |
| x86_64 | `rbx`, `rbp`, `r12` through `r15`, `rsp`, resume address | `r12` entry, `r13` argument |
| AArch64 | `x19` through `x29`, `sp`, resume address | `x19` entry, `x20` argument |
| RISC-V | `s0` through `s11`, `sp`, resume address | `s0` entry, `s1` argument |
| LoongArch | `$fp`, `$s0` through `$s7`, `$sp`, resume address | `$s0` entry, `$s1` argument |

x86 reserves one zero-valued word below the aligned top so the first C function observes the SysV entry stack shape. The other backends start with the aligned top directly.

On a later switch, assembly stores a local resume label in the outgoing instruction pointer. Restoring that context jumps to the label and returns from `hal_cpu_context_switch()` on the old call stack.

## FP, SIMD, and vector state

Context switching is eager. Each backend saves the outgoing complete supported FP or vector image before the integer switch and restores the incoming image before changing stacks. There is no lazy ownership or device-not-available handoff.

`struct hal_cpu_fp_context` reserves 1088 bytes plus alignment slack and provides a 64-byte-aligned data pointer. Architecture compile-time assertions ensure the fixed storage can contain the native image.

- x86 uses the 512-byte FXSAVE image. New images set x87 control word `0x037f` and MXCSR `0x1f80`. Userspace is compiled for SSE2 with AVX families disabled.
- AArch64 saves all 32 128-bit `q` registers plus FPCR and FPSR, for 520 bytes.
- RISC-V saves all 32 64-bit FP registers, FCSR, vector control state, and all 32 vector registers, for 832 bytes with the current 128-bit vector length.
- LoongArch saves all 32 256-bit LASX registers, eight condition-code values, and FCSR, for 1036 bytes.

`hal_cpu_fp_init()` runs on every CPU during binding. AArch64 rejects CPUs without both implemented FP and Advanced SIMD fields. RISC-V enables FP and vector state but returns false unless `vlenb` is exactly 16. x86 enables FXSAVE support. LoongArch enables FP, LSX, and LASX state.

Kernel C compilation disables ordinary FP and vector generation in each platform `meson.build`. The assembly save and restore code is the intentional exception. This preserves the live userspace image while the kernel executes between entry and return.

## Scheduler switch path

The scheduler path in `core/threading/sched.c` is:

1. Select a runnable thread and activate its address space.
2. Publish its kernel entry stack and mark it current with `sched_set_current()`.
3. If the outgoing thread is exiting, record it for deferred reaping.
4. Disable local interrupts when switching from an existing context.
5. Call `hal_cpu_context_switch()`.
6. On the resumed or first-entered stack, call `sched_complete_context_switch()`.

The x86 HAL also clears the live TSS I/O bitmap during the switch. Process-specific I/O permissions are reloaded on the final userspace return path.

The scheduler can suspend a trap handler. Its full native exception frame remains on that thread's kernel stack while the cooperative context records where the kernel call chain should resume. This is why a userspace thread owns a dedicated kernel stack and why the stack cannot be reclaimed before the scheduler publishes `ZOMBIE`.

## Kernel entry stacks

`sched_set_current()` stores the selected thread's `kernel_stack_top` in `cpu.kernel_entry_stack_top`. If a selected descriptor has no thread stack, as for the idle thread, it uses `cpu.boot_stack_top`.

The architectures consume this value differently:

- x86 copies it to TSS `rsp0` in `x86_64_prepare_user_return()`.
- RISC-V copies it into the per-CPU `sscratch` entry-state record in `riscv64_prepare_user_return()`.
- LoongArch writes it to privileged `SAVE1` in `loongarch64_prepare_user_return()`.
- AArch64 lower-level exceptions use the live `SP_EL1`. Context switching already selects the kernel stack, so its prepare hook only finishes deferred scheduler work.

x86 also owns a separate 16 KiB per-CPU IST stack for NMI, double fault, and machine check. NMI deliberately skips scheduler exit hooks because a suspended thread context on the shared IST stack could be overwritten by a later NMI.

## Failure behavior and tests

Context initialization failure is returned to thread creation before the thread becomes runnable. FP initialization failure during CPU binding is fatal. `hal_cpu_context_switch()` silently returns for null arguments, but scheduler code only calls it with two established records.

`test/thread/initialization.c`, `test/sched/dispatch.c`, and `test/platform/x86_64/userspace_test.c` cover context shape visible to core code. `kernel/test/selftests/thread_bootstrap.c` exercises actual first entry. `kernel/test/selftests/cpu.c` checks remote CPU dispatch and verifies that AArch64 application processors run kernel threads with `SP_EL1` selected.
