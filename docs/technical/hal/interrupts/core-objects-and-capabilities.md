# Core objects and kernel capabilities

## Interrupt object

`struct interrupt` in `core/interrupt.c` contains:

- a per-object spinlock and routing-table link
- fixed-source or message kind
- a retained Signal and stable Signal ID while bound
- allocated event and delivery range
- source identity and architecture state
- reference and in-flight publication counts
- bound, pending, retriggered, and destroying state

`interrupt_table_lock` protects the routing list, duplicate source claims, event allocation, and quarantine list. The table owns one structural reference. A caller owns another reference until `interrupt_release()`.

## Dispatch lifetime

`interrupt_handle_event()` finds the event while holding the table lock, locks the object, then releases the table lock. `interrupt_prepare_publication_locked()` retains the Signal, adds an Interrupt reference, and increments `dispatch_count` before unlocking.

Signal publication happens without the Interrupt lock. Completion reacquires the lock, decrements `dispatch_count`, releases the Signal, and drops the temporary Interrupt reference. Unbind and destroy call `interrupt_synchronize_dispatch()` after detaching the Signal and wait until this count reaches zero. This prevents freeing the object or Signal during an in-flight publication.

If an initial Signal publication fails, an edge-triggered source or message endpoint clears `pending` and `retriggered`. For a level source, core tries to unmask and clears `pending` only when unmask succeeds. A still-asserted level may then deliver again. A failed publication of a remembered edge or message retrigger instead restores `retriggered` while preserving `pending`, so another Signal readiness notification can retry.

## Destruction

`interrupt_destroy()` holds the table lock then the object lock, sets `destroying`, and asks the HAL to deinitialize the source or message endpoint. Failure clears `destroying` and leaves the object published for retry.

On success it removes the table entry, detaches any Signal, waits for dispatch completion, drops binding references, then drops the table's structural reference. Storage is freed only when the final caller or capability reference is released.

## Kernel capability provider

`kernel/src/capability/interrupt.c` exposes two object types:

- the Interrupts resource with `CALL`, `READ`, `MANAGE`, `ALLOCATE`, and `DELEGATE`
- each Interrupt with `CALL`, `READ`, `MANAGE`, `DESTROY`, and `DELEGATE`

The resource resolves source and message identities, claims fixed sources, and allocates messages. Resolve operations require `READ`, source claim requires `MANAGE`, and message allocation requires `ALLOCATE`. An Interrupt requires `READ` for info, `MANAGE` for bind and unbind, and `DESTROY` for explicit destruction.

`struct kernel_interrupt` retains the core object and records the process that most recently bound it. Process cleanup unbinds only when that process still matches. Capability delegation does not duplicate the hardware object. All grants address the same managed Interrupt.

The zero-grants lifecycle event attempts hardware destruction. If deinitialization fails, the managed object remains alive with no grants so the source or endpoint is not silently reused. Response publication rollback destroys the newly created capability. A deinitialization failure in that path likewise leaves the hardware resource quarantined rather than available for a second claim.

There is no capability operation for hardware EOI or explicit rearm. Signal lifecycle drives rearm inside core.
