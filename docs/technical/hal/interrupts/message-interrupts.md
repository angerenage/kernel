# Message-signaled interrupts

Message allocation returns an address and 32-bit data value that a device can write. The HAL also activates the corresponding controller endpoint. Core never programs the device itself.

## Allocation flow

`interrupt_allocate_message()` performs this sequence:

1. Decode the message domain and optional producer from the context token.
2. Allocate an Interrupt object and a quarantine node.
3. Enumerate every HAL message range with the requested domain.
4. Choose a supported target for each range.
5. Under `interrupt_table_lock`, allocate the first free event and publish the object.
6. Call `hal_interrupt_message_init()` to activate delivery and compose the device message.
7. On success, retain the event reserve with the live Interrupt.
8. Return the address, data, and Interrupt object.

If one matching range is exhausted, allocation continues with later ranges. x86 uses this to skip the syscall vector between its low and high MSI ranges.

## Architecture encodings

x86_64 returns the architectural MSI address `0xfee00000 | APIC_ID << 12` and uses the allocated vector as data. No remapping or controller object is created.

GICv2 V2M returns the frame address plus `0x40` and the allocated SPI as data. GICv3 MBI returns `GICD_SETSPI_NSR`, or the firmware `mbi-alias` plus that offset, and the SPI as data. Both program group, priority, routing, and enable state before returning.

RISC-V IMSIC returns the target hart's interrupt-file page and the allocated identity as data. `riscv64_imsic_set_enabled()` synchronously applies the enable on the target CPU.

LoongArch has three encodings:

- PCH MSI returns the firmware message address and vector data
- direct AVEC encodes vector and CPU in the address and returns zero data
- RedirectINT returns a redirect address and a table index as data, backed by an allocated GPID record

See the architecture controller pages for discovery and routing constraints.

## Binding and completion

Message endpoints are active before Signal binding. An arrival while unbound is consumed and discarded. Binding does not call a HAL unmask operation for messages.

Core uses the same `pending` and `retriggered` state as edge sources. Repeated messages while one publication is outstanding collapse to one later publication. Signal readiness clears `pending` or publishes the remembered retrigger.

There is no message acknowledgement syscall. Device-specific status acknowledgement belongs to the userspace driver. Signal readiness only completes the kernel delivery cycle.

## Teardown

`hal_interrupt_message_deinit()` disables the controller endpoint where hardware provides one. x86 MSI and direct LoongArch AVEC only clear software state because the device owns message generation. The device must be stopped or reprogrammed before teardown if stale writes are possible.

Ordinary destruction moves the retained event reserve to permanent quarantine because core cannot prove that the producer has stopped. A driver may instead disable the producer, unbind the Interrupt, and invoke the explicit quiescence operation. Destruction after that transition frees the reserve and permits safe event reuse. Quiescence is rejected for fixed sources, bound messages, failed routes, and messages already being destroyed.

Controller teardown differs:

- GIC and PCH MSI disable the allocated delivery ID
- IMSIC disables the ID and clears pending state on the target
- RedirectINT disables and removes the GPID table entry, waits for invalidation, then frees the GPID
- x86 and direct AVEC rely on device quiescence
