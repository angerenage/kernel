# Architecture differences and test boundaries

## Execution comparison

| Mechanism | x86_64 | AArch64 | RISC-V | LoongArch |
| --- | --- | --- | --- | --- |
| CPU-local pointer | `IA32_GS_BASE` | `TPIDR_EL1` | kernel `tp`, restored from `sscratch` state | kernel `$tp`, restored from `SAVE4` |
| User entry stack | TSS `rsp0` | live `SP_EL1` | per-CPU `sscratch` state | privileged `SAVE1` |
| Kernel context | SysV callee-saved registers | `x19` through `x29` | `s0` through `s11` | `$fp`, `$s0` through `$s7` |
| Extended state | FXSAVE x87 and SSE | 32 Q registers, FPCR, FPSR | FP plus fixed 128-bit vector state | LASX plus FCC and FCSR |
| User return | `iretq` or validated syscall `sysretq` | `eret` | `sret` | `ertn` |
| Syscall entry | SYSCALL or vector `0x80` | SVC exception | user ECALL exception | syscall exception |
| Scheduler kick | LAPIC IPI | GIC SGI plus `sev` | SBI IPI | architecture IPI mailbox |
| Periodic source | PIT IRQ0 | virtual timer PPI | SBI timer | local periodic timer |

## Shared guarantees

The following behavior is shared by the implemented backends:

- CPU-local binding occurs before local interrupt setup and scheduler use.
- Kernel thread stacks are 16-byte aligned at initial C entry.
- Context switching eagerly preserves the complete FP or vector state supported by the userspace build.
- A privilege-crossing trap uses the selected thread's kernel stack.
- Interrupt-exit rescheduling runs before final userspace cancellation and upcall delivery.
- Complete userspace context restore requires both a saved magic value and user-privilege frame state.
- A CPU kick is a wake request, not a synchronous scheduling acknowledgement.

## Architecture-specific constraints

x86 userspace is limited to the FXSAVE model. AVX and later vector extensions are disabled in userspace build flags. NMI, double fault, and machine check share one per-CPU IST stack. NMI cannot schedule from its return path.

AArch64 interrupt initialization verifies execution at EL1. The source documents non-secure EL1 as the expected Limine UEFI environment, but does not separately test the security state. `hal_cpu_fp_init()` requires implemented FP and Advanced SIMD. Local setup selects `SP_EL1` even when a Limine application processor entered using EL1t.

RISC-V requires supervisor execution, SBI IPI and remote-fence support for SMP, SBI TIME for the periodic timer, and a nonzero timebase frequency from Device Tree or ACPI RHCT. The current vector save format requires `vlenb == 16`, matching the 128-bit userspace build setting.

LoongArch requires the boot address-space description to translate the TLB-refill and machine-error entries to physical addresses. Its CPU ID and IPI paths accept architecture IDs no wider than 11 bits. The userspace build enables LASX while kernel C disables LSX and LASX generation.

AArch64, RISC-V, and LoongArch obtain serial MMIO bases from Device Tree or ACPI SPCR. x86_64 uses SPCR when available but keeps the standard PC COM1 port as a compatibility fallback. Fixed values such as the x86 MSI destination address and the LoongArch RedirectINT window are architecture-defined encodings, not assumed firmware device locations.

## Direct architecture test coverage

Hosted tests directly exercise x86 userspace and syscall frames and part of AArch64 exception return. Cross-compiled kernel selftests cover CPU startup, thread entry, interrupts, and scheduling on the other targets.

## Related documentation

Thread ownership and deferred stack reclamation are documented in [threads and execution contexts](../core/execution/threads-and-contexts.md). Scheduler state and remote tick handling are documented in [scheduling and preemption](../core/execution/scheduling.md). Upcall queue semantics are documented in [signals and userspace upcalls](../core/signals/index.md).
