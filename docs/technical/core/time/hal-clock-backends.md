# HAL clock backends

## Shared contract and lifetime

`include/hal/clock.h` defines one process-wide clock backend. `hal_clock_init()` prepares static platform state. `hal_clock_start()` accepts a requested periodic rate, a callback, and a borrowed context pointer. It reports whether programming succeeded. `hal_clock_frequency()` returns the actual integer rate, which can differ from the request. `hal_clock_stop()` disables periodic delivery where the backend can complete teardown. `hal_clock_seal()` makes the running configuration immutable when another clock contract depends on its rate.

The same interface exposes a continuous counter through `hal_clock_monotonic_frequency()` and `hal_clock_monotonic_counter()`. The periodic timer and monotonic counter can share hardware, but their availability is reported independently.

Each backend protects configuration with an interrupt-saving `clock_lock`. There is one callback slot rather than one timer per CPU. Starting an already running source first tears down or disables the prior source, then installs the new record. A failed restart does not promise to preserve the previous periodic service. Start and stop requests are rejected or ignored after sealing.

Interrupt handlers invoke the borrowed callback outside the configuration call path. A positive callback count accounts for every interval elapsed since the previous deadline. A zero count reports runtime programming failure after the backend has published frequency zero. The production owner uses static callback functions and a null context, so their lifetime exceeds the active source.

## x86_64

`platforms/pc_x86_64/hal/clock.c` uses two independent mechanisms.

- The periodic source is PIT channel 0, programmed by `pit_init()` in `hal/interrupts/pic.c`.
- The continuous source is `RDTSC` only when CPUID reports invariant TSC support and Limine supplied a nonzero TSC frequency in `boot_info`.

PIT setup divides 1,193,182 Hz by the requested frequency. Divisors outside 1 through 65,535 fail. The quotient is reported as the actual rate. IRQ0 is claimed through the fixed interrupt-source HAL, routed to `cpu_current()`, and unmasked only after the callback record is published. `clock_handle_irq()` matches the allocated delivery vector. PIC or APIC end-of-interrupt handling remains in the interrupt dispatcher.

The TSC read is ordered with `lfence` before and after `rdtsc`. The backend does not calibrate the TSC itself and does not use PIT ticks as its HAL monotonic counter.

## AArch64

`platforms/pc_aarch64/hal/clock.c` uses the architectural virtual counter and virtual timer.

`CNTFRQ_EL0` supplies the frequency and `CNTVCT_EL0` supplies the continuous count. The periodic interval is `counter_hz / requested_hz`, clamped to at least one counter tick. The actual frequency is derived from that interval.

The virtual timer interrupt is discovered from the third timer entry of an `arm,armv8-timer` or `arm,armv7-timer` Device Tree node, or from the ACPI GTDT virtual-timer GSIV. Only GIC private peripheral interrupt IDs 16 through 31 are accepted. `aarch64_gic_local_source_init()` binds that PPI to the current CPU.

`aarch64_clock_fire()` calculates how many intervals passed at the current absolute deadline, advances the next deadline beyond the current counter, writes `CNTV_CVAL_EL0`, then supplies the elapsed count to the handler.

## RISC-V

`platforms/pc_riscv64/hal/clock.c` reads the `time` CSR. It discovers the time-base frequency from the root `cpus` Device Tree node's `timebase-frequency`, falling back to the ACPI RHCT field.

Periodic delivery uses the SBI TIME extension to program an absolute deadline. Starting enables the supervisor timer bit in `sie`. Stopping clears that bit and asks SBI to move the deadline to `UINT64_MAX`.

`clock_handle_irq()` accepts only supervisor timer interrupt code 5. It advances the stored deadline beyond the current counter and supplies the elapsed interval count to the handler. Initial SBI programming failure rolls back the running state. A later SBI programming failure disables supervisor timer delivery, clears the published periodic frequency, and calls the handler with zero so scheduler waits cannot remain stranded.

## LoongArch

`platforms/pc_loongarch64/hal/clock.c` derives the timer rate from CPUCFG words 4 and 5. `rdtime.d` supplies the continuous counter.

The periodic source uses the local timer configuration CSR. Its interval is clamped to at least four counter ticks and rounded upward to a multiple of four. The reported frequency is the counter rate divided by that interval. Starting clears pending timer state, enables periodic mode, and unmasks timer interrupt bit 11 in `ECFG`.

`clock_handle_irq()` accepts an interrupt exception with timer bit 11 set. It clears the timer interrupt before calling the common handler. Stopping disables the timer CSR, clears pending state, masks the interrupt bit, and clears the callback record.

## Architecture comparison

| Architecture | Continuous counter | Periodic mechanism | Firmware dependency |
|---|---|---|---|
| x86_64 | invariant TSC | PIT channel 0 and fixed IRQ0 | Limine TSC frequency |
| AArch64 | virtual counter | virtual timer PPI | Device Tree timer node or ACPI GTDT for the interrupt |
| RISC-V | `time` CSR | SBI absolute deadline | Device Tree time base or ACPI RHCT |
| LoongArch | `rdtime.d` | local periodic timer CSR | CPUCFG frequency fields |

Controller routing and acknowledgement are documented in the [HAL interrupt chapter](../../hal/interrupts/index.md). The firmware parsers are documented in [firmware descriptions](../../firmware/descriptions.md).
