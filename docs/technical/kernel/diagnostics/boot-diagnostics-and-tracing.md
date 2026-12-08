# Boot diagnostics and tracing boundary

Normal diagnostics are independent of crash capture. They use ordinary allocation, formatted output, scheduler threads, and initialized subsystems. They are not safe substitutes for the emergency crash path.

## Activation

`kernel_boot_diagnostics_enabled()` in `kernel/src/boot/diagnostics.c` enables diagnostics when the command line contains bare or true-valued `debug`, `kernel.debug`, or `loglevel=debug`.

The `kernel_boot_debug` Meson option does not compile a different diagnostic implementation. It appends `loglevel=debug` to the generated Limine command line. The command-line parser and image generation are documented in [image construction and command line](../../boot/image-and-command-line.md).

## Boot snapshots

`kernel_main()` records the enabled state after firmware discovery, serial initialization, topology construction, and BSP binding.

Before PMM initialization it can print or display:

- entry into `kernel_main()`
- framebuffer geometry and a full-screen test gradient
- the complete Device Tree hierarchy with raw property bytes
- every boot memory-map entry and the total usable size
- every boot module name, path, address, and size

The framebuffer function writes pixels directly and assumes the discovered format is usable as the test pattern expects. It runs only in the explicitly enabled diagnostic path.

After memory and global hardware initialization, diagnostics print PMM and heap totals, the kernel virtual granule count, and discovered IOMMU descriptors. After AP startup they print present and online CPU counts. Successful init launch prints its PID, entry address, and main-thread ID.

These functions report observations. Their output does not participate in initialization decisions and failures to print are not surfaced to `kernel_main()`.

## Scheduler reporter

After init starts, `boot_start_diagnostics_reporter()` spawns detached kernel thread `kernel/diagnostics` only when diagnostics are enabled and the 100 Hz runtime clock reported a nonzero frequency.

The first call to `kernel_boot_diagnostics_scheduler_report()` allocates and captures one baseline `sched_cpu_stats` entry per discovered CPU. Once per second, later calls print uptime and per-CPU deltas for total, userspace-thread, and kernel ticks, run-queue depth, context switches, timeslice preemptions, and yields.

The output uses terminal cursor movement to rewrite the preceding report. Counter regression is treated as a reset and the current value becomes the delta. Allocation failure prints one unavailable message and the next interval retries preparation. If the diagnostics thread cannot start, boot logs the failure and continues.

## Userspace runtime diagnostics

Debug builds define `RUNTIME_DIAGNOSTICS` for userspace. System wrappers use macros in `userspace/include/runtime/diagnostic.h` to retain the latest process-local failure description. This facility is protected by its own spin lock, is not thread-local, and is not sent to the kernel crash path.

The implementation and lifetime rules are documented in [runtime concurrency, failures, and tests](../../userspace/runtime/concurrency-failures-and-tests.md). The device manager is the current direct consumer of `runtime_diagnostic_get()` when reporting a worker-spawn failure.

## Tracing boundary

Tracing is compiled out unless `kernel_trace` is enabled. The build also adds `kernel.trace=1`, a duration, and an export transport to the generated command line. `kernel_main()` initializes tracing after the runtime clock and capabilities, before launching init, then starts a detached automatic-stop thread after init launch.

The implementation in `kernel/src/trace.c` uses fixed per-CPU buffers and emits scheduler, syscall, capability, memory, and selected userspace duration records. `scripts/ktrace.py` validates and converts a finalized binary trace for Perfetto. Tracing allocation or autostop failure is logged and boot continues.

Tracing does not feed `struct kernel_crash_record`, and crash handling does not finalize or export an active trace. The supported build and capture commands remain documented in `README.md`.
