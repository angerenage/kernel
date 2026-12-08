# Initialization and dispatch

## Boot ordering

`kernel_main()` in `kernel/src/init.c` initializes interrupts after memory and firmware discovery:

1. `hal_interrupts_init_global()` installs architecture-wide state and discovers or prepares controllers.
2. `hal_interrupts_init_local(cpu_current())` installs BSP-local trap and controller state.
3. `interrupt_init()` enables core object publication.
4. The BSP enables local interrupts and becomes online.
5. Each AP calls `hal_interrupts_init_local()` from `kernel_cpu_mp_entry()`, installs its scheduler idle thread, publishes `ONLINE`, and only then enables local interrupts.

Every backend supports at most 64 CPU indices in its local-ready arrays. `cpu_interrupts_set_ready()` publishes readiness only after local setup succeeds.

## Architecture setup

x86_64 builds all 256 IDT entries, installs a user-callable syscall gate, remaps and masks the PIC, parses MADT I/O APIC routes, and records the BSP as the legacy target. Local setup installs the exception stack and TSS, initializes the LAPIC, reloads the IDT, and initializes syscall MSRs.

AArch64 requires Non-secure EL1. Global setup selects GICv3 when firmware describes it, otherwise GICv2. Local setup installs `VBAR_EL1`, selects the kernel stack, initializes the CPU interface or redistributor, and enables the scheduler SGI.

RISC-V global setup only marks the HAL ready. PLIC, APLIC, and IMSIC probing is lazy. Local setup installs `stvec` and `sscratch`, clears SSIP, enables supervisor software interrupts, initially disables timer and external delivery, then synchronizes IMSIC enable state and recomputes whether SEIE is needed.

LoongArch global setup discovers the controller graph from Device Tree or MADT and rejects initialization when neither source yields a usable external controller. Local setup installs normal, TLB refill, and machine-error entries, initializes EIOINTC and AVEC state, clears and enables IOCSR IPI actions, and enables CPU cascade pins.

## External delivery

Architecture assembly saves the native frame and calls the platform C handler. This page describes only hardware IRQ dispatch. See [exceptions and syscalls](../exceptions-and-syscalls.md) for synchronous traps and return frames.

The common delivery pattern is:

1. Read or derive the native interrupt ID.
2. Handle private clock or IPI IDs first.
3. Convert an external ID to `struct hal_interrupt_event`.
4. Call `interrupt_handle_event()`.
5. If no core route exists, mask the source where the controller permits it.
6. Complete controller acknowledgement or end-of-interrupt processing.

Acknowledgement ordering is native. x86 sends PIC or LAPIC EOI after dispatch. GIC reads IAR before dispatch and writes EOIR afterward. PLIC reads the claim register, dispatches, then writes the claim value back. IMSIC uses `STOPEI`, which consumes the top pending ID. EIOINTC clears its ISR bits before core dispatch. HTVEC clears each pending vector after dispatch.

## Spurious and unknown events

x86 LAPIC vector 255 is treated as spurious and receives no EOI. PIC IRQ7 and IRQ15 check the in-service register. A spurious IRQ7 receives no EOI. A spurious IRQ15 sends EOI only to the master PIC. Unhandled legacy ISA vectors are masked when possible. An unknown x86 vector outside the legacy range is acknowledged without reverse-mapping it to an I/O APIC source or disabling an MSI producer.

GICv2 and GICv3 treat IDs 1020 through 1023 as spurious. Unknown valid GIC IDs are disabled before EOI. RISC-V PLIC and direct APLIC paths disable an unhandled source. An IMSIC ID with no core route is consumed but not disabled by the handler.

LoongArch EIOINTC and HTVEC try to find and mask the PCH leaf that generated an unknown vector. Unhandled LIOINTC and LPC bits are disabled. If an interrupt exception remains after the recognized controller and CPU input paths, the platform records an unexpected-interrupt crash.

## Scheduling interaction

The assembly return path calls the architecture `*_maybe_preempt_on_interrupt_exit()` hook, which delegates to `sched_handle_interrupt_exit()`. Hardware handlers do not directly switch threads. Scheduler IPIs only make the target leave idle or notice runnable work. See [timers, CPU kicks, and scheduling](../timers-and-kicks.md).
