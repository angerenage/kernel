# HAL CPU initialization and SMP support

Boot firmware supplies CPU topology and launches application processors. Core code owns CPU lifecycle and scheduler state. The CPU HAL provides the architecture-local binding, execution facilities, and inter-processor transport needed after a CPU begins executing kernel code.

See [CPU discovery and startup](../boot/cpu-startup.md) for topology construction and the launch handshake. See [kernel initialization](../kernel/initialization.md) for the global ordering.

## Shared CPU record

`struct cpu` in `include/core/cpu.h` is owned by core code rather than the HAL. It contains topology identity, lifecycle state, the current-thread publication, kernel entry stack state, scheduler flags, interrupt nesting counters, bootstrap stack bounds, and deferred switch cleanup.

Architecture code obtains the current record through `cpu_current()` after `cpu_bind_current()` installs it. The storage mechanism is:

- `IA32_GS_BASE` on x86_64
- `TPIDR_EL1` on AArch64
- `tp` in RISC-V kernel execution
- `$tp` in LoongArch kernel execution

RISC-V and LoongArch trap entry restore the kernel CPU pointer from privileged scratch state before calling C. x86_64 entry assembly addresses the record through `gs`. AArch64 retains `TPIDR_EL1` as privileged state.

The owning CPU publishes `current_thread` with release semantics through `cpu_current_thread_store()`. A remote `cpu_current_thread_load()` is only a snapshot. It neither retains the thread nor permits unsynchronized access to mutable thread fields.

## Local CPU initialization

`kernel_cpu_boot_bind_current()` in `kernel/src/boot/cpu_boot.c` coordinates three local operations:

1. `cpu_bind_current()` installs the CPU-local pointer.
2. `hal_paging_init_local()` installs architecture-local paging state.
3. `hal_cpu_fp_init()` enables and initializes FP, SIMD, or vector facilities used by the kernel and saved thread contexts.

Failure of local paging or FP initialization enters `hcf()`. A release store records whether reading `cpu_current()` returned the expected pointer. That record supports startup diagnostics but does not itself stop later initialization.

The same binding path runs on the bootstrap CPU and every application processor. Local interrupt setup remains separate because exception vectors, controller CPU interfaces, and syscall controls are installed only after binding.

## Floating-point and vector facilities

`hal_cpu_fp_init()` establishes the local execution facility expected by the context-switch implementation. The exact enabled state differs by architecture and is described with context save and restore in [execution contexts](contexts-and-switching.md).

This initialization is per CPU. Enabling facilities on the bootstrap processor does not prepare application processors. The boot entry stubs perform only the minimum setup needed to reach C safely, after which the common binding path establishes the normal state.

## SMP transport preparation

`hal_cpu_prepare_smp()` validates or prepares the transport later used for scheduler kicks and hardware synchronization. It runs once after global interrupt initialization and before application processors are released.

- x86_64 prepares LAPIC IPI delivery
- AArch64 prepares the selected GIC backend for SMP delivery
- RISC-V requires the SBI IPI and remote-fence extensions
- LoongArch requires its IPI backend and validates architecture IDs against the controller's 11-bit CPU ID field

Failure is fatal when the discovered topology contains more than one CPU. A single-CPU boot does not require the transport.

## Runtime operations

`hal_cpu_kick()` sends a scheduler wake request after core code publishes work for another CPU. Acceptance by the controller is reported synchronously, while handling remains asynchronous. Delivery mechanisms and retry behavior are documented in [timers and CPU kicks](timers-and-kicks.md).

`hal_cpu_park()` enters the architecture idle instruction without changing the interrupt state. It is used by fatal and permanent parking paths. `hal_cpu_idle()` is the scheduler-specific primitive: after the scheduler checks its run queue with IRQs masked, it enters low power and returns with maskable IRQs enabled. This closes the check-to-sleep race for scheduler kicks. x86_64 uses the architecturally atomic `STI; HLT` sequence; AArch64, RISC-V, and LoongArch wait with IRQs masked, then enable delivery after their wait instruction resumes for a pending interrupt. Both the bootstrap CPU and application processors use this primitive for ordinary idle execution.

Hardware synchronization operations can require remote TLB or cache actions. Their controller and architecture-specific behavior belongs to [paging](paging/index.md), [IOMMU](iommu/index.md), and the relevant interrupt pages rather than the CPU startup contract.

## Invariants and limits

- A CPU-local pointer must be bound before code uses `cpu_current()`.
- Local paging and execution facilities are initialized independently on every CPU.
- Global interrupt-controller discovery precedes SMP transport preparation.
- An accepted IPI is not an acknowledgment that the target consumed the request.
- The HAL does not own topology records, lifecycle transitions, idle threads, or run queues.
- RISC-V fallback bootstrap identification returns zero. Limine-provided topology avoids that fallback.

## Tests

`test/cpu/topology.c`, `test/cpu/state.c`, and `test/cpu/interrupts.c` cover the core record and publication rules in hosted tests. `kernel/test/selftests/cpu.c` verifies real CPU identity, local binding, local interrupt readiness, application-processor dispatch, and architecture-specific synchronization. `kernel/test/selftests/thread_bootstrap.c` verifies that a prepared architecture context reaches its entry function.
