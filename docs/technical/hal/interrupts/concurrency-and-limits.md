# Concurrency, failure, and test boundaries

## Locking and publication invariants

Core uses lock order `interrupt_table_lock` then `interrupt->lock` when both are needed. Both locks are IRQ-saving, allow exception context, and use `SPINLOCK_ORDER_INTERRUPT`. Dispatch acquires the object lock before releasing the table lock, so destruction cannot remove and free the selected object between lookup and retention.

The table's structural reference keeps every published object alive. Each in-flight Signal publication holds another reference and contributes to `dispatch_count`. Teardown detaches routing before waiting for that count, so no new dispatch can join the old Signal.

Architecture controller serialization is separate. x86 I/O APIC, GIC distributor, RISC-V PLIC and lazy-probe locks, and the LoongArch controller lock protect register read-modify-write sequences. RISC-V IMSIC shadow state uses atomic words and generations.

## Failure and rollback

Fixed-source claim publishes the table entry before HAL initialization. Initialization failure calls `interrupt_destroy()`, which removes the entry because inactive HAL state deinitializes successfully. Signal bind rolls back the binding when source unmask fails.

Source unbind and destruction preserve the object when masking fails. A level-source mask failure during dispatch instead marks the route failed, suppresses Signal publication, and lets the architecture handler disable the unhandled input. The failed route cannot be rebound.

Fixed-source initialization validates fallible controller access before changing registers. APLIC restores its prior source and target fields if its final IMSIC enable step fails. Successful teardown leaves the input masked and resets the route and electrical fields owned by the backend to a defined baseline.

Message initialization failure removes the table entry and does not quarantine the event. After successful initialization, ordinary destruction permanently quarantines the event because a stale producer write may still arrive. A driver that has disabled the producer, removed its binding, and explicitly quiesced the Interrupt permits destruction to reclaim the event. AHCI uses this sequence during controller cleanup.

Unknown hardware events are masked where a controller-to-source lookup exists. Raw x86 MSI vectors and IMSIC IDs cannot be traced back to a device by the handler. They are consumed without disabling the producer.

## Current limits

- CPU-local readiness arrays and several routing bitmaps support at most 64 CPUs.
- Edge and message retrigger state is one bit. Repeated arrivals are coalesced without a count.
- There is no source migration or target-affinity API after creation.
- Message teardown depends on the device being quiesced. x86 MSI and direct AVEC have no HAL-controlled producer disable.

## Test coverage

Hosted core tests in `test/ipc/interrupt.c` cover masked fixed-source initialization, range allocation, target and configuration forwarding, level rearm, edge retrigger coalescing, level-mask failure, Signal completion barriers, publication failure, routing-table references, message quiescence, safe event reuse, and permanent quarantine. They use `test/mocks/hal/interrupts.c`, so they do not exercise hardware registers or native acknowledgement.

`test/kernel_capability/interrupt.c` covers resource and Interrupt rights, delegation, source exclusivity, process cleanup, zero-grant destruction, response rollback, deinitialization failure quarantine, result mapping, and zero-initialized message responses. `source_lifecycle_preserves_capabilities_when_destroy_fails`, `failed_zero_grants_destroy_quarantines_source`, and `response_rollback_failure_removes_grant_and_quarantines_source` exercise the failure lifetimes.

`kernel/test/selftests/cpu.c` runs `kernel_selftest_cpu_interrupt_source_lifecycle()` and `kernel_selftest_cpu_interrupt_message_lifecycle()` on the active backend. Architecture cases check x86 vector gaps, GIC SPI boundaries, PLIC and APLIC domains, IMSIC local and remote message setup, and LoongArch fixed and message controller composition. Hosted interrupt-policy tests cover bounded IMSIC generation waits, counter wrap, and LoongArch firmware-source fallback.

The AArch64 SMP selftest stresses reuse of the scheduler SGI during cache synchronization. LoongArch and AArch64 also exercise synchronization while another CPU waits with maskable interrupts disabled. These tests cover kernel-private delivery paths, not device-generated source interrupts.

No identified test injects PIC or LAPIC spurious vectors, GIC spurious IDs, unknown IMSIC messages, PLIC claim values, LoongArch cascade faults, or real device MSI traffic. Firmware parser rollback after accepted records, interrupt storms, target CPU removal, message-range exhaustion on hardware, and concurrent destroy during native delivery remain untested.

## Source map

- HAL contract: `include/hal/interrupts.h`
- Core objects: `include/core/interrupt.h` and `core/interrupt.c`
- Capability provider: `kernel/src/capability/interrupt.c`
- x86_64: `platforms/pc_x86_64/hal/interrupts/`
- AArch64: `platforms/pc_aarch64/hal/interrupts/`
- RISC-V: `platforms/pc_riscv64/hal/interrupts/`
- LoongArch: `platforms/pc_loongarch64/hal/interrupts/`
- Hosted tests: `test/ipc/interrupt.c` and `test/kernel_capability/interrupt.c`
- Generic IRQ state tests: `test/cpu/interrupts.c`
- Hardware selftests: `kernel/test/selftests/cpu.c`
