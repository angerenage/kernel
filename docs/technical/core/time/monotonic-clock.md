# Monotonic clock

## Selected-source state

`core/time.c` implements a single system-wide monotonic clock. Its static state records:

- `monotonic_source`, which is `NONE`, `HARDWARE`, or `SCHEDULER`
- `monotonic_origin`, the first counter sample
- `monotonic_frequency`, the selected counter rate
- `monotonic_last_ns`, the largest nanosecond result published so far

`time_monotonic_init()` in `include/core/time.h` is a boot-time initialization operation. It first publishes `NONE` and clears the high-water mark. It then prefers `hal_clock_monotonic_frequency()` plus a successful `hal_clock_monotonic_counter()` sample. If that path is unavailable, it uses the active periodic frequency and `sched_tick_count()`, then seals the periodic configuration. Initialization fails if neither source has a nonzero usable frequency or the fallback source cannot be sealed.

The epoch is always arbitrary. A hardware origin can be a counter value accumulated since reset or firmware startup. A scheduler origin is the current global tick count. Callers observe elapsed time since `time_monotonic_init()`, not uptime since power-on and not wall-clock time.

## Read path

`time_monotonic_now()` performs the following steps.

1. Reject a null output pointer.
2. Acquire-load the selected source.
3. Read the HAL counter or `sched_tick_count()`.
4. Subtract the captured origin. A counter below the origin produces zero elapsed ticks.
5. Convert elapsed ticks to nanoseconds using the captured frequency.
6. Raise `monotonic_last_ns` with atomic compare-and-exchange when the candidate is newer.
7. Return the candidate or the previously published high-water mark, whichever is larger.

The high-water mark prevents a regressing hardware sample or concurrent reader from making an observed value decrease. It does not repair the underlying counter and it does not interpolate between samples.

For example, the `core_time` test selects a 3 Hz counter at origin 10. Counter value 12 is two ticks later and converts to 666,666,666 ns. The reported resolution is 333,333,334 ns because `time_monotonic_resolution_ns()` rounds the duration of one counter tick upward.

## Conversion and overflow

`monotonic_ticks_to_ns()` separates whole seconds from the residual counter ticks. `monotonic_fractional_ns()` uses bitwise long division to compute the fractional product without forming `remainder * 1,000,000,000`, which could overflow 64 bits.

Conversion saturates at `UINT64_MAX` when whole seconds or the final addition cannot be represented. Resolution is also rounded upward and has a minimum of 1 ns for a source faster than 1 GHz. A source frequency of zero has no resolution.

## Concurrency invariants

Initialization writes the origin and frequency before release-storing the selected source. Readers acquire-load the source before using those immutable fields. Concurrent reads share only the atomic high-water mark.

The implementation does not serialize concurrent reinitialization with readers. Production calls `time_monotonic_init()` once during boot. The API comment describes boot initialization rather than a runtime source-change operation.

The scheduler fallback captures the periodic frequency once. Sealing prevents later start and stop calls from changing that rate. A backend can still report runtime loss, which freezes the fallback at its last published value while deadline waiters are released through the scheduler failure path.

## Source-specific behavior

The hardware path can continue to report monotonic time independently of periodic interrupt delivery. This is the normal path on AArch64, RISC-V, and LoongArch when their counter frequencies are available. x86_64 also requires invariant-TSC support and a bootloader-provided TSC frequency.

The scheduler fallback advances only when the local scheduler tick path advances the global counter. If periodic delivery stops, monotonic time freezes rather than becoming unavailable. A failed hardware read after hardware selection makes that individual call fail. There is no automatic transition to the scheduler source.
