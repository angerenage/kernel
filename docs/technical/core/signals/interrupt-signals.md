# Interrupt-originated Signals

An Interrupt can bind to one Signal, and a Signal can retain one Interrupt. The binding connects hardware pending state to forced Signal publication without exposing controller acknowledgement through the Signal API.

## Binding ownership

`kernel_interrupt_bind_handler()` in `kernel/src/capability/interrupt.c` requires `CAP_MANAGE` on the Interrupt and `CAP_SIGNAL` on the supplied Signal capability. `interrupt_bind()` in `core/interrupt.c` retains both objects, installs the cross-pointers, records the Signal ID, and unmasks a fixed source. Failure rolls back both sides and their retained references.

The Signal-side pointer owns one Interrupt reference. The Interrupt-side pointer owns one Signal reference. Unbind, Interrupt destruction, Signal destruction, and bound-process cleanup break both edges. An Interrupt mask failure leaves the binding intact for retry.

Signal destruction prepares Interrupt detachment while retaining both cross-references. Registry removal commits the detach and releases them. If registry removal unexpectedly fails, rollback restores both pointers and the bound state before reopening the Signal. A failed rollback unmask leaves the restored Interrupt pending and masked so a later readiness request can retry it.

## Hardware event publication

`interrupt_handle_event()` resolves the HAL event under the routing-table lock, then locks the Interrupt. For a new event it sets `pending`, retains both objects for dispatch, and publishes a zero payload with kernel sender through `signal_send_interrupt()` after releasing the Interrupt lock.

Level-triggered fixed sources are masked before publication. Edge sources remain unmasked. An event arriving while already pending sets the single `retriggered` bit for edge and message interrupts. Further events coalesce into that bit. This retains the fact of another event, not an exact event count.

Interrupt publication uses forced admission. If a protected full queue makes preflight fail, Signal state and synchronous waiters are unchanged. The Interrupt path clears pending state or attempts to unmask a level source. Failure while republishing a remembered retrigger restores `retriggered` so a later readiness request can retry.

## Completion barrier

Before each handler enqueue, Signal code increments `interrupt_upcalls_outstanding` and transfers one retained Signal reference into the request. Failed enqueue decrements the counter and releases the reference immediately. Delivery moves the reference from the queued request into active upcall state. A successfully queued or active interrupt-origin request remains outstanding until one of these paths calls `signal_interrupt_upcall_complete()`:

- the handler invokes the upcall-return syscall
- handler removal or Signal cleanup purges the queued request
- target thread upcall-state destruction discards queued or active requests

Completion consumes the retained Signal reference and updates that exact object without resolving its reusable numeric ID. The reference keeps a destroyed Signal alive while an autonomous one-shot or active request still needs completion accounting. A later Signal can reuse the numeric ID without receiving the earlier request's completion. `test/ipc/interrupt.c` covers destruction, ID reuse, and late completion while the replacement has its own outstanding request.

Persistent interrupt-handler requests carry `USER_UPCALL_FLAG_INTERRUPT_REARM`. Their successful return requests readiness. The first completion records `interrupt_rearm_requested`. Actual `interrupt_signal_ready()` is deferred until the outstanding count reaches zero, so one fast handler cannot rearm while another notification from the same publication remains queued or active.

One-shot requests do not carry the rearm flag. Ordinary Signal sends also do not participate in the barrier. Purge and thread destruction complete interrupt requests with `request_rearm = false`.

## Synchronous consumers and rearming

`signal_try_wait()` requests readiness when it finds no unseen value. `signal_wait()` requests readiness before committing to block, then rechecks because an edge retrigger can publish immediately. Handler registration also requests readiness. These operations let a new or drained consumer release an Interrupt that remains pending.

`interrupt_signal_ready()` applies hardware policy:

- A pending level source is unmasked and cleared only when HAL unmask succeeds.
- A pending edge or message interrupt republishes when `retriggered` is set.
- Otherwise it clears the pending state.

An interrupt publication with no handlers can leave the Interrupt pending until a synchronous consumer reaches the empty-wait path or a handler registers. A one-shot-only publication likewise does not automatically rearm after completion. Tests record this as current behavior.

The interrupt routing, dispatch references, and controller-specific masking operations are documented in [core interrupt objects](../../hal/interrupts/core-objects-and-capabilities.md) and [fixed sources](../../hal/interrupts/fixed-sources.md).
