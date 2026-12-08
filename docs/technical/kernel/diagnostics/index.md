# Kernel diagnostics and crash handling

The kernel has three separate observability paths:

- boot diagnostics print optional discovery and scheduler state during a normal run
- tracing records an optional bounded profiling session
- crash handling captures an unhandled exception or explicit panic and then halts

They share output devices and build configuration, but they do not share state or failure policy. Crash handling avoids the normal formatted-output path after it owns a failure. Boot diagnostics and tracing are optional and never make an otherwise valid boot fail.

This chapter focuses on crash handling and diagnostics. Tracing is included only to define its boundary.

## Implementation map

- [Crash entry and ownership](crash-entry-and-ownership.md) follows unhandled architecture exceptions, explicit panic, per-CPU state, and first-writer ownership.
- [Crash records and stack walking](crash-records-and-stack-walking.md) describes captured fields, architecture mappings, build identity, stack bounds, and trace flags.
- [Crash output and final halt](crash-output-and-halt.md) covers readable records, the compact wire format, URL and QR presentation, emergency serial output, and terminal CPU state.
- [Boot diagnostics and tracing boundary](boot-diagnostics-and-tracing.md) documents normal diagnostic activation, scheduler reports, userspace diagnostics, and the limited role of tracing.
- [Concurrency, limits, and tests](concurrency-limits-and-tests.md) collects nonblocking crash-path rules, fixed capacities, failure behavior, and present coverage.

The architecture exception path before crash capture is documented in [exceptions and syscalls](../../hal/exceptions-and-syscalls.md). Boot ordering is documented in [kernel initialization](../initialization.md).

The common crash structures and entry points are declared in `include/kernel/crash.h`. `kernel/src/crash.c` owns live crash state and presentation. `kernel/src/crash_record.c` implements record formatting, build-ID parsing, stack walking, wire encoding, and URL construction. `kernel/src/crash_qr.c` validates the framebuffer and draws the QR symbol.

Each architecture fills `struct kernel_crash_record` from its native exception frame in `platforms/*/hal/interrupts/interrupts.c`. The final halt primitives are in `platforms/*/hal/hcf.c`.

Normal boot diagnostics are implemented by `kernel/src/boot/diagnostics.c` and called from `kernel/src/init.c`. Userspace wrapper diagnostics are a separate process-local facility documented in [runtime concurrency, failures, and tests](../../userspace/runtime/concurrency-failures-and-tests.md).
