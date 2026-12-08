# Fixed sources and routing

## Claim flow

`interrupt_claim_source()` in `core/interrupt.c` performs the fixed-source transaction:

1. Decode trigger and polarity.
2. Recover the HAL source from the opaque token.
3. Query source information, claimability, and configuration support.
4. Choose a fixed or routable target.
5. Allocate `struct interrupt` with one caller reference.
6. Under `interrupt_table_lock`, reject an existing claim of the same source.
7. Allocate a free delivery event and publish the object with a structural reference.
8. Call `hal_interrupt_source_init()` with the selected target and event.
9. On failure, destroy the published object and release the caller reference.

Successful HAL initialization must leave the source initialized and masked. Hardware cannot publish into an unbound Signal during claim.

## Controller programming

The HAL state in `struct hal_interrupt_source_state` records enough information to mask the exact route later. Depending on architecture, this includes an I/O APIC register base and redirection index, a GIC register base or target index, a RISC-V target and route, or a LoongArch controller route.

Initialization normally performs these actions while masked:

- select trigger and polarity when programmable
- choose the delivery vector or ID
- select the CPU destination
- set group and priority where the controller exposes them
- retain whether core should treat the source as edge-triggered

Deinitialization masks the source, resets the route and electrical fields owned by the backend to its defined baseline, and marks state inactive. A later claimant starts from that masked baseline rather than inheriting the previous claimant's target or trigger selection.

## Binding and arming

`interrupt_bind()` binds exactly one Signal. It retains both objects, records the Signal ID, calls `signal_bind_interrupt()`, then unmasks a fixed source. If unmasking fails, it rolls back the Signal relationship and leaves the Interrupt unbound.

`interrupt_unbind()` masks a fixed source before detaching the Signal. A mask failure preserves the binding and returns `INTERRUPT_FAILED`. Successful unbind clears pending and retrigger state, waits for in-flight publications, and releases the Signal.

There is no public mask or unmask operation. Binding arms the fixed source. Unbinding disarms it.

## Level delivery

Core treats `source_state.edge_triggered == false` as level-sensitive or conservatively unknown:

1. The architecture handler acknowledges or claims the controller event.
2. `interrupt_handle_event()` masks the source before setting `pending`.
3. Core publishes one kernel Signal.
4. The source remains masked while the Signal consumer handles the event.
5. Signal readiness calls `interrupt_signal_ready()`.
6. Core unmasks the source and clears `pending` only if unmask succeeds.

GICv2 and GICv3 read the controller configuration bit when firmware trigger mode is requested, so core follows the effective edge or level mode. Standard PLIC hardware exposes no trigger classification, so PLIC sources use conservative level handling and may coalesce an opaque edge source until Signal completion.

## Edge delivery

Edge sources remain unmasked after delivery. The first event sets `pending` and publishes. A later event while pending sets the single `retriggered` flag. When the Signal becomes ready, core publishes one further event and clears `retriggered`.

This is bounded coalescing. Any number of edges while both `pending` and `retriggered` are set still produce one later publication. The implementation does not count edge occurrences.

## Unhandled source behavior

If an event has no table entry, `interrupt_handle_event()` returns `false`. A platform handler may then mask an identifiable source, such as a GIC SPI, PLIC input, APLIC source, or legacy x86 PIC IRQ. The x86 handler does not reverse-map an unknown routed vector in the I/O APIC and MSI range to a source, so it sends EOI without masking that source. If an object exists but is unbound or destroying, core returns `true` and consumes the event. Fixed sources should normally be masked while unbound, so this path mainly covers delivery already in flight during teardown.
