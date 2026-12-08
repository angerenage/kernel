# Inter-processor interrupts

IPIs are kernel-private and are not enumerated as fixed sources or message ranges. Scheduler wakeups use `hal_cpu_kick()`. Cache, paging, and other hardware synchronization may reuse the same delivery hardware with separate generation state.

## Scheduler kicks

`core/threading/sched.c` calls `hal_cpu_kick()` after placing work on another CPU or requesting rescheduling.

x86_64 sends LAPIC wake vector `0xfe`. The handler sends EOI and returns. AArch64 sends scheduler SGI 1 through `GICD_SGIR` or `ICC_SGI1R_EL1`. GICv3 may broadcast when affinity level 0 exceeds 15 and Range Selector support is absent. RISC-V uses SBI `SEND_IPI`, which raises SSIP. LoongArch sends the IOCSR wake action bit with blocking delivery enabled.

The architecture `hal_cpu_kick()` functions request prompt scheduler attention on the target CPU.

## Synchronization delivery

x86_64 uses maskable LAPIC vectors for ordinary wake and I/O-bitmap invalidation. Paging and cache synchronization use NMI delivery so a target spinning with maskable interrupts disabled can still acknowledge. `sync_nmi_armed[]` prevents duplicate NMI sends while a target is already armed. The NMI handler services cache and paging generations before returning.

AArch64 uses the scheduler SGI for both wakeups and cache synchronization notification. After reading IAR, the GIC handler calls `aarch64_cache_poll_sync()` before EOIR. This consumes the active SGI before publishing an acknowledgement, allowing a later generation to become pending rather than being lost through SGI coalescing.

RISC-V uses SBI software interrupts for scheduler kicks and remote IMSIC register application. The SSIP handler clears the software interrupt, applies pending IMSIC enable and pending-clear words, then recomputes SEIE. Paging uses SBI RFENCE directly rather than the software-interrupt path.

LoongArch IOCSR IPIs carry separate wake, TLB, and cache action bits. `loongarch64_ipi_handle()` clears all pending action bits and executes a barrier before generation acknowledgements. The exception handler invokes paging and cache handlers for their bits. `loongarch64_ipi_poll_sync()` lets lock-wait paths service TLB and cache requests with local interrupts disabled.

## Completion and failure

Scheduler kicks have no acknowledgement. Synchronization clients maintain their own generation and acknowledgement records. Their waits and fatal failure behavior are documented with the relevant subsystem, including [TLB synchronization](../paging/tlb-synchronization.md).

IMSIC remote enable and disable is an interrupt-controller-specific synchronous operation. It increments a requested generation, kicks the target, and waits until `riscv64_imsic_sync_local()` publishes that generation or a newer one. A rejected kick fails the operation. An accepted kick receives a finite guest-progress budget, after which the operation also fails instead of keeping the initiating CPU in an unbounded wait.
