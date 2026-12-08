# Core foundations

Several `core` subsystems depend on a small set of synchronized containers and CPU state. These mechanisms are internal to the kernel executable. They do not form part of the userspace ABI.

## Stable identifiers

`struct id_table` in `include/core/id_table.h` maps an inclusive integer range to object pointers. `core/id_table.c` stores an allocation bitmap and pointer slots in one growable allocation. IDs are assigned from the high watermark until removal creates a reusable free-list entry. `id_table_alloc_fresh()` deliberately ignores that free list.

The table protects all structural state with an interrupt-saving spinlock. A plain `id_table_lookup()` returns only a borrowed pointer. Subsystems that permit concurrent destruction use `id_table_lookup_retain()` so the object-specific retain callback runs before the table lock is released.

The table owns its storage, but never the registered objects. `id_table_deinit()` invalidates the table and frees the storage without destroying remaining entries.

## Fixed-capacity queues

`struct ring_buffer` in `include/core/ring_buffer.h` owns a fixed allocation created by `ring_buffer_init()`. Enqueue, dequeue, peek, and count operations use an interrupt-saving spinlock. Enqueue fails when the queue is full and dequeue fails when it is empty. Neither operation grows the buffer.

`ring_buffer_front_acquire()` exposes the oldest element while retaining the buffer lock. Its successful result must be paired with exactly one `ring_buffer_front_release()`. The caller chooses at release time whether to consume the element. Channels use this form to validate a queued capability request before removing it.

## Spinlocks and lock classes

`core/sync/spinlock.c` implements spinlocks with an atomic exchange on acquisition and a release store on unlock. `spinlock_lock_irqsave()` disables local interrupts before acquiring the lock and restores the previous interrupt state after release.

When `CORE_LOCK_DEBUG` is enabled, each CPU records acquired lock orders. The checks reject recursive acquisition, decreasing lock order, an IRQ-safe lock acquired with interrupts enabled, and a lock used from exception context without the corresponding flag. The build enables this mode with kernel selftests. The order definitions are in `include/core/lock.h`.

These checks are diagnostic behavior, not a runtime deadlock recovery mechanism. A violation prints state and enters `hcf()`.

## CPU topology

`core/cpu/cpu.c` owns the fixed CPU topology created by `cpu_topology_init()`. Each `struct cpu` records its logical index, firmware identity, role, lifecycle state, scheduler pointer, current thread, and debug lock state. The HAL stores and retrieves the current CPU pointer through `hal_cpu_set_current()` and `hal_cpu_current()`.

Topology setup precedes the physical memory manager and heap. `kernel/src/boot/cpu_boot.c` therefore uses fixed arrays for discovery records and application-processor boot stacks. The current implementation accepts at most 64 CPUs and assigns each application processor a 16 KiB static bootstrap stack.

## Tests

`test/core/id_table_test.c`, `test/ipc/ring_buffer.c`, and `test/cpu/spinlock.c` exercise allocation reuse, queue boundaries, and debug lock validation. `test/cpu/topology.c` and `test/cpu/state.c` cover topology and CPU state transitions.

Continue with [the memory subsystem](memory/index.md) or [threads, scheduling, and synchronization](execution/index.md).
