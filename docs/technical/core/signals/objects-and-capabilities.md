# Signal objects and capabilities

`struct signal` is declared in `include/core/signal.h` and implemented in `core/signal.c`. It contains the latest `signal_message`, a publication generation, handler and wait lists, an interrupt binding, a wait queue, a lazily created capability object identifier, and a reference count. Its interrupt-saving `lock` protects every mutable field except the reference counter's atomic decrement.

## Creation and references

`signal_create()` allocates and zeroes the object, initializes the Signal and scheduler wait-queue locks, sets the reference count to one, then inserts the pointer into the global `signal_table`. IDs begin at one. Allocation or ID-table failure returns null and publishes nothing.

The initial reference is the owner reference associated with the registry entry. `signal_acquire(id)` looks up the ID and calls `signal_retain()` while the ID table still protects the pointer. Retain refuses a closing Signal, a zero count, and counter overflow. Callers release transient references with `signal_release()`. Storage is freed only after registry removal consumes the owner reference and every transient reference is gone.

A handler binding and a synchronous wait binding each retain their target `uthread`. Ordinary queued upcalls do not retain the Signal or the binding. Their copied provenance is used for later purge. Interrupt-origin upcalls retain their exact Signal until completion accounting finishes.

## Capability publication

`kernel_signal_grant()` in `kernel/src/capability/signal.c` verifies that the target is still registered, then obtains the lazily created kernel capability object whose object ID is the Signal ID. Capability-object creation deduplicates concurrent candidates. Publication and replacement of the cached capability-object ID use the Signal lock, so all grants converge on one canonical object. A grant failure leaves that object available for retry. Each operation acquires both the capability object and the Signal before touching core state.

The capability object observes final-grant removal. When no grants or active calls remain, it closes and destroys an unbound Signal after a conditional capability-object check. Delegated grants participate in the same count, so dropping an original grant does not reclaim the Signal while a descendant remains. An Interrupt binding remains an independent kernel owner and prevents abandoned-grant cleanup until that binding is gone.

`syscall_signal_create()` in `kernel/src/syscall/signal.c` creates the Signal and grants the calling process:

`CAP_CALL | CAP_SIGNAL | CAP_READ | CAP_WAIT | CAP_MAP | CAP_DESTROY | CAP_DELEGATE`

Failure to create the initial grant destroys the new Signal. Delegated grants address the same Signal and can reduce rights through the ordinary capability rules.

Rights are operation-specific:

| Operation | Required right |
| --- | --- |
| Direct send | `CAP_SIGNAL` |
| Direct latest-value read | `CAP_READ` |
| Direct wait and try-wait | `CAP_WAIT` |
| Set or clear handler through `cap_call` | `CAP_MAP` |
| Remove the calling thread's wait subscription | `CAP_WAIT` |
| Diagnostic state read | `CAP_READ` |
| Destroy | `CAP_DESTROY` |

Generic `cap_call` routing also requires `CAP_CALL`. The direct send, read, and wait syscalls do not. `kernel_signal_acquire()` verifies the capability recipient, rights, and kernel-handler identity so another kernel object type cannot be used as a Signal.

The direct syscall layer validates and faults in userspace output ranges before an operation that may block or publish. It copies results afterward with `syscall_copy_to_user()`. A late copy failure does not undo a publication or restore a synchronous cursor that already consumed a message.

## Destruction

`signal_destroy()` performs these steps:

1. Set `closing` under the Signal lock and detach the interrupt pointer.
2. Ask a bound Interrupt to mask and detach through `interrupt_signal_destroying()`.
3. Remove the ID-table entry so no new references can be acquired.
4. Cancel pending wake work for active persistent handlers and drain wake work for retired one-shot handlers.
5. Detach handler and wait lists, clear the remembered value, and invalidate the Signal ID.
6. Destroy the capability object, which invalidates all grants.
7. Wake blocked waiters, purge revocable queued upcalls, release retained threads, and consume the owner reference.

Explicit destruction follows all seven steps. Final-grant cleanup uses the same teardown after it has closed the Signal and conditionally removed the unused capability object.

See [concurrency and cleanup](concurrency-and-cleanup.md) for capability publication races and thread teardown.
