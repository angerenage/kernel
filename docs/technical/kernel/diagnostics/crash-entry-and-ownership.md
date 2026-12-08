# Crash entry and ownership

Structured crash capture begins only after ordinary recovery paths fail. Architecture dispatchers first handle syscalls, controller interrupts, page faults, and userspace exceptions. If no path consumes the event, the dispatcher calls `kernel_crash_begin()`, fills the returned record from its native exception frame, and calls `kernel_crash_finish()`.

The four call sites are:

- `x86_64_handle_interrupt()` in `platforms/pc_x86_64/hal/interrupts/interrupts.c`
- `handle_exception()` in `platforms/pc_aarch64/hal/interrupts/interrupts.c`
- `handle_exception()` in `platforms/pc_riscv64/hal/interrupts/interrupts.c`
- `handle_exception()` in `platforms/pc_loongarch64/hal/interrupts/interrupts.c`

These paths never return after crash ownership is acquired.

## First-writer ownership

`kernel_crash_begin()` immediately disables local interrupts and selects a record slot from `cpu_current()->index`. If CPU state is unavailable or the index exceeds `KERNEL_CRASH_MAX_CPUS`, it uses slot zero.

The function then calls `kernel_crash_try_claim()` on the single global `crash_owner`. The candidate is the one-based slot index, leaving zero as the unclaimed value. The compare-and-exchange makes the first caller the only CPU allowed to render or present a report. A losing CPU enters `hcf_silent()` without touching shared crash buffers.

The owner uses one of 64 static `kernel_crash_record` slots. Rendering, wire encoding, URL construction, and QR state also use single static buffers. The global ownership claim is therefore the synchronization invariant that makes those buffers exclusive.

The crash path does not allocate memory, acquire scheduler locks, or wait for other CPUs. It disables interrupts only on the reporting CPU. There is no stop request or acknowledgement protocol for the remaining CPUs.

## Published system metadata

`kernel_crash_publish_system_metadata()` runs in `kernel_main()` immediately after PMM, address spaces, the heap, and DMA initialization. It publishes the discovered CPU count and total managed physical memory with release stores. If a framebuffer exists, it copies the `boot_framebuffer` descriptor and then publishes a readiness flag.

Crash entry reads those values with acquire loads. A crash before publication therefore records zero for unavailable system totals and cannot use the retained framebuffer. Capture does not attempt to rediscover either resource.

After resetting the chosen record, `kernel_crash_begin()` adds current CPU index, processor ID, and architecture ID when `cpu_current()` is available. It also parses the linked kernel build-ID note. The exception dispatcher supplies the architecture-specific register and cause fields afterward.

## Explicit panic

`kernel_panic()` converts an intentional fatal condition into the same architecture exception path used for hardware traps.

1. Disable local interrupts.
2. Select the current CPU's panic slot.
3. Store the reason and detail value.
4. Publish the slot's pending flag.
5. Execute `__builtin_trap()`.

The resulting architecture exception calls `kernel_crash_take_panic()`. An atomic exchange consumes the pending flag. When present, the dispatcher changes the record cause to `KERNEL_CRASH_CAUSE_PANIC` and copies the reason and detail.

Only one panic may be pending per CPU. Calling `kernel_panic()` again before the first trap consumes its slot enters `hcf_silent()`. A trap without pending panic metadata remains classified as an exception or unexpected interrupt.

## Direct halt paths

`hcf()` and `hcf_silent()` are not aliases for `kernel_panic()`.

`hcf()` prints `kernel: hcf` through normal `printf()` and then calls `hcf_silent()`. The silent form executes an architecture halt loop using `hlt`, `wfi`, or `idle 0`. It does not construct a crash record.

Core invariant checks, unrecoverable cleanup failures, several HAL synchronization failures, and `boot_fail()` currently use `hcf()` directly. Structured register capture, wire output, and QR presentation occur only when control reaches the crash functions through an unhandled exception or `kernel_panic()`.
