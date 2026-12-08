# Publication and synchronous waiting

The public message types are in `include/base/signal.h`. A `signal_message` contains the authenticated sender process ID and four 64-bit payload words. Userspace sends receive the caller's process ID. Hardware publications use `SIGNAL_SENDER_KERNEL`.

## Ordinary publication

`signal_send_internal()` in `core/signal.c` is the shared send path:

1. Clear optional receiver and delivery outputs.
2. Lock the Signal and reject a closing object.
3. Advance `generation`, store the message as `latest`, and set `has_value`.
4. Attempt one upcall enqueue for every registered handler.
5. Install a private pending message for every synchronous receiver whose `waiting` flag is set.
6. Unlock the Signal.
7. Wake the scheduler wait queue when a blocked receiver was filled.
8. Interrupt handler target threads outside the Signal lock.

The generation advances for every successful publication even when no receiver exists or every handler queue is full. It increments from `UINT64_MAX` to 1 rather than to zero. At that boundary, every synchronous cursor is rebased to zero under the Signal lock. A binding with a private pending delivery keeps its message and receives a zero pending cursor, so consuming it cannot hide the newly remembered generation 1 value.

`receiver_count` includes every registered handler and each synchronous receiver actively waiting at the publication point. `delivery_count` includes successful handler enqueues and private values installed for blocked waits. An inactive synchronous subscription is not counted because it observes the remembered generation on its next wait.

Normal publication is best effort across handlers. A full or dying target can make delivery count smaller than receiver count without failing the send. Queue-full rejection increments that thread's saturating dropped counter.

## Remembered reads

`signal_read()` returns `latest` when `has_value` is set. It neither creates a subscription nor advances a receiver cursor. The direct read syscall reports success with a zero return value when no message has ever been published.

The `SIGNAL_OP_READ` capability call is a different operation. It returns generation, handler and wait counts, blocked waiter depth, and queue statistics scoped to the calling thread. It does not return the payload.

## Synchronous receiver state

The first `signal_try_wait()` or `signal_wait()` allocates one `signal_wait_binding` for the pair of Signal and current `uthread`. Allocation happens outside the Signal lock after an initial lookup, then insertion rechecks closing state, duplicate registration, and the thread's `dying` flag. The binding retains the thread until unsubscribe, thread cleanup, or Signal destruction.

Each binding contains:

- `last_seen_generation`, the remembered-value cursor
- `pending` and `pending_generation`, the exact value that woke a blocked call
- `pending_delivery`, which protects that private value from later publications
- `waiting`, which marks an active blocking attempt

`signal_take_wait_value_locked()` consumes a private pending delivery first. Otherwise it returns `latest` when its generation differs from the binding cursor. Separate threads therefore consume remembered publications independently. One thread may also receive the same publication once through its handler and once through its wait binding.

## Try-wait

`signal_try_wait()` rejects a missing, terminated, or canceled current userspace thread. It creates the subscription if needed, then returns the pending or latest unseen value. If none exists, it calls `signal_interrupt_request_ready()` and returns `SIGNAL_WOULD_BLOCK`. The syscall translates that result into successful completion with a zero received flag.

## Blocking wait

`signal_wait()` loops until a value or terminal condition appears:

1. Check cancellation.
2. Lock the scheduler wait queue, then the Signal.
3. Recheck closure, binding presence, and available value.
4. If empty, release both locks and request readiness from a bound Interrupt.
5. Reacquire both locks and recheck because rearming can publish immediately.
6. Set `waiting`, then call `sched_block_current_interruptible_locked()` with `THREAD_BLOCK_SIGNAL`.
7. After wake, loop and consume the private value or observe closure and cancellation.

Taking the wait-queue lock before the final predicate check closes the publication-to-block lost-wakeup window. Send installs the private message under the Signal lock, then wakes after releasing it. A second publication cannot overwrite that private message because the first clears `waiting`. The later publication remains in `latest` for the next call.

After an upcall enqueue succeeds, Signal publication calls `sched_interrupt_thread()` while draining its binding wake list. If the target is blocked in a Signal wait, the wait returns `SIGNAL_WAIT_INTERRUPTED` and leaves the upcall queued for final userspace return. Cancellation and interruption clear `waiting` but keep the subscription and cursor. `signal_unregister_wait_receiver()` removes the current thread's subscription only while it is not actively waiting.
