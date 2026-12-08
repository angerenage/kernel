# HAL interrupt implementation

The interrupt HAL describes hardware source namespaces and delivery namespaces without exposing a common controller model. Platform code discovers controllers, programs routes, decodes delivered events, and acknowledges hardware. `core/interrupt.c` owns allocation, publication, Signal binding, and object lifetime. The kernel capability provider authorizes userspace access to those core objects.

## Implementation map

- [Contracts, domains, and identities](contracts-and-domains.md) distinguishes sources, delivery events, message contexts, targets, and architecture-private interrupts.
- [Initialization and dispatch](initialization-and-dispatch.md) follows global and per-CPU setup, trap entry handoff, controller acknowledgement, spurious events, and unexpected delivery.
- [Fixed sources and routing](fixed-sources.md) explains resolution, claiming, electrical configuration, event allocation, masking, binding, and teardown.
- [Message-signaled interrupts](message-interrupts.md) explains event reservation, MSI composition, controller activation, explicit quiescence, fallback quarantine, and architecture encodings.
- [Inter-processor interrupts](inter-processor-interrupts.md) covers scheduler kicks and the interrupt mechanisms reused by hardware synchronization.
- [Core objects and kernel capabilities](core-objects-and-capabilities.md) describes delivery state, Signal completion, references, dispatch exclusion, rights, and process cleanup.
- [x86_64 and AArch64 controllers](x86-and-aarch64.md) describes PIC, I/O APIC, LAPIC, GICv2, GICv3, V2M, and GIC message-based interrupts.
- [RISC-V and LoongArch controllers](riscv-and-loongarch.md) describes PLIC, APLIC, IMSIC, LIOINTC, HTVEC, EIOINTC, PCH controllers, AVEC, and RedirectINT.
- [Concurrency, failure, and test boundaries](concurrency-and-limits.md) collects locking, rollback, failure behavior, implementation limits, and coverage.

## Layer boundary

The HAL owns controller programming and architecture state in `include/hal/interrupts.h` and `platforms/*/hal/interrupts/`. It does not own Signals, userspace handlers, or capabilities.

Core owns one `struct interrupt` per claimed fixed source or allocated message endpoint. It assigns a `struct hal_interrupt_event`, translates delivery into a kernel Signal, and retains the HAL state until destruction. The kernel provider in `kernel/src/capability/interrupt.c` publishes this object as a capability.

Exception classification and syscall entry remain in [exceptions and syscalls](../exceptions-and-syscalls.md). Scheduler behavior after interrupt return remains in [timers, CPU kicks, and scheduling](../timers-and-kicks.md). Paging and MMIO mapping details remain in the [HAL paging documentation](../paging/index.md).
