# Concurrency, limits, and tests

## Crash-path invariants

The structured crash path relies on a deliberately small set of invariants:

- local interrupts are disabled before claiming or filling a record
- one global atomic owner serializes all static report buffers
- losing CPUs halt without reading or writing report state
- the framebuffer descriptor is copied before its release-published readiness flag
- stack memory is read only after the frame record fits a known kernel or boot stack range
- output operations are bounded and do not allocate or acquire normal serial locks
- every presentation failure ends in the same silent halt

There is no recovery transition. `crash_owner`, emergency serial state, and report buffers are never reset during a boot. A panic slot's pending flag is consumed by the exception path before that CPU halts.

## Fixed limits

The principal capacities are declared in `include/kernel/crash.h`:

| Resource | Limit |
| --- | --- |
| CPU record slots | 64 |
| saved integer registers | 32 |
| trace addresses including the fault PC | 8 |
| readable rendering buffer | 4096 bytes |
| Git commit storage | 40 hexadecimal characters plus terminator |
| build ID | 20 bytes |
| URL buffer | 1024 bytes |

QR working storage is 3918 bytes in `include/kernel/crash_qr.h`. The QR library can produce symbols from version 1 through 40, but drawing also requires the framebuffer to fit the symbol and quiet zone at a minimum scale of two.

The crash slot index falls back to zero when CPU state is unavailable or outside the 64-slot range. The owner still records any CPU fields that are available after the claim.

## Current output boundary

Crash records are transient static memory. The implementation prints them through emergency serial and may display an encoded URL. It has no disk writer, firmware-variable writer, reboot handoff, remote transport, or userspace retrieval API.

Only one CPU contributes a record. Other CPUs are neither sampled nor stopped by the crash owner. The readable trace contains raw addresses and at most eight entries. Symbolization is external to this path.

Direct `hcf()` callers bypass structured capture. This includes many invariant checks and fatal boot failures. Those paths provide the short normal-console marker when possible, then halt.

## Test coverage

`test/crash/record.c` covers:

- reset and immutable build metadata
- valid, truncated, and foreign build-ID notes
- both frame layouts
- alignment, bounds, reversed frames, cycles, and truncation flags
- architecture register names
- bounded readable rendering
- first-writer ownership
- compact wire encoding and URL formatting

`test/crash/qr.c` covers QR encoding, validated drawing, color placement, and rejection of an unsafe framebuffer without writes.

These are hosted unit tests. They do not execute the four native exception-entry paths, emergency serial backends, simultaneous multi-CPU crashes, or the final architecture halt instructions.

`test/syscall/trace.c` covers argument validation and disabled-tracing results for the userspace tracing syscalls. The scheduler, memory, capability, and architecture suites cover the mechanisms that emit records, but they do not validate a complete captured trace session.
