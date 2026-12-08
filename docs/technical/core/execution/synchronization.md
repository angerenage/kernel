# Sleeping synchronization

The primitives in `core/sync/` block through scheduler wait queues. Their state locks are interrupt-saving spinlocks with lock class `SPINLOCK_ORDER_MUTEX`. Queue locks use the scheduler lock class. The established handoff order is primitive state lock, then wait-queue lock, then release of the primitive lock before dispatch.

These are kernel synchronization objects. There is no futex or equivalent shared-userspace wait primitive in this implementation.

## Mutexes

`struct mutex` records an owner, a waiter queue, and a link in the owner's `thread.owned_mutexes` list. Mutexes are nonrecursive.

`mutex_lock()` follows this loop:

1. Check cancellation.
2. Lock mutex state and claim an unowned mutex.
3. Treat recursive acquisition as fatal.
4. Lock the waiter queue while still holding mutex state.
5. Raise each owner in the mutex wait chain to at least the waiter's priority.
6. Release mutex state and block atomically on the queue.
7. After wake, recompute the owner's inherited priority and retry the ownership predicate.

Unlock validates the current owner, removes the mutex from its owned list, recomputes that thread's priority across its other owned mutexes, clears ownership, and wakes one waiter. Ownership is not handed directly to the woken thread. A newly arriving thread can claim the mutex before the waiter runs. Thread exit releases every mutex in the ownership list and wakes one waiter per released mutex.

Priority inheritance scans all waiters on every mutex in an owner's list and propagates a boost through mutexes on which those owners are waiting. The traversal records visited mutexes, stops at a cycle, and has a limit of 64 distinct mutexes. Timeout, wake, and cancellation recompute priorities along the same chain after a waiter leaves. `test/core/mutex_test.c` and `kernel/test/selftests/sched_mutex.c` cover ownership, contention, timeouts, direct and transitive inheritance, cycle termination, and priority restoration.

## Reader-writer locks

`struct rwlock` records a reader count, writer owner, number of waiting writers, and separate reader and writer queues. Writer holds are linked into the owning thread. Each thread also has 16 allocation-free slots that record its distinct read-held rwlocks and recursive hold counts.

Readers can enter only when there is no writer and no waiting writer. The first blocked writer increments `waiting_writers`, which prevents later readers from extending the read phase. Writer unlock wakes one writer when any are waiting, otherwise it wakes all readers. A writer that times out or is canceled decrements the waiting count and wakes readers if it removed the last writer preference.

`rwlock_downgrade()` converts the current writer into one reader. It admits queued readers only when no writer is waiting. There is no read-to-write upgrade operation and no priority inheritance.

Writer and reader unlock both validate the current owner. Releasing another thread's read hold is rejected. Repeated read acquisition of one rwlock uses one ownership slot, while acquiring a seventeenth distinct read lock fails in try and timed forms and is fatal in the nonfallible blocking form. Thread exit removes all write and read holds, updates reader counts, and wakes the next eligible waiters. Recursive write locking and blocking read acquisition by the current writer are fatal. Tests are in `test/core/rwlock_test.c` and `kernel/test/selftests/rwlock.c`.

## Semaphores

`struct semaphore` contains a `size_t` count and one wait queue. Acquire consumes a positive count. Otherwise it locks the queue before releasing count state and blocks, then retries.

`semaphore_release()` rejects count overflow, increments the count, and wakes one waiter. The increment is not reserved for that waiter. A different thread can consume it first, so FIFO wait-queue order does not guarantee FIFO permit acquisition or starvation freedom.

`semaphore_acquire_cancelable()` returns false for cancellation instead of terminating the thread. The regular and timed forms call `kthread_testcancel()` and treat cancellation as a cancellation point. Tests are in `test/core/semaphore_test.c` and `kernel/test/selftests/semaphore.c`.

## Condition variables

`struct condvar` is only a wait queue. It stores no predicate and has no association with a specific mutex.

`condvar_wait()` requires the current thread to own the supplied mutex. It locks the condition queue before releasing mutex ownership, wakes one mutex waiter, and blocks. This ordering closes the release-to-wait lost-wakeup window. On every return path it reacquires the mutex before testing cancellation.

`condvar_timed_wait()` also reacquires the mutex before returning false for timeout. Signal wakes one waiter and broadcast wakes all. Wakeup does not imply that a caller's predicate is true, so callers must check the predicate in a loop while holding the mutex.

Tests in `test/core/condvar_test.c` and `kernel/test/selftests/condvar.c` cover release-and-wait ordering, mutex reacquisition, signal, broadcast, timeout, and cancellation.

## Object lifetime

None of these types has a destroy function, reference count, or closed state. The owner of the containing storage must ensure there are no owners, waiters, concurrent operations, or future accesses before freeing or reinitializing an object.
