# Driver launch and supervision

One `struct dm_driver_binding` in `userspace/programs/device_manager/src/supervisor.h` records the selected driver, device, lifecycle state, generation, retry count, process authority, rejection history, exit result, and captured output tails.

## Launch flow

`binding_launch()` in `supervisor.c` performs these steps on the manager's server thread:

1. Increment the binding generation and enter `DM_DRIVER_STARTING`.
2. Open and cache the catalog executable through the registry and VFS if it is not already cached.
3. Prepare a process through the `elf64` loader service.
4. Run it with no arguments and the fixed `DEVICE_DRIVER_CAPABILITY_COUNT` capability vector.
5. Install the manager as the process guardian.
6. Drop the returned initial-thread capability.
7. Spawn a detached manager thread that waits on the process capability.
8. Enter `DM_DRIVER_RUNNING` once the monitor thread exists.

There is no driver readiness handshake. Running means only that process creation and monitor setup succeeded. A driver publishes services or creates children later through its own protocol flow.

The startup capability vector contains the device grant, private captured stdout and stderr streams, and only the root authorities requested by the catalog entry. Unrequested slots are invalid. A requested optional DMA or I/O-port root can also be invalid on a platform where it is unavailable. The manager does not reject that catalog entry before launch.

The device grant has call, read, and manage rights. Root grants use the masks in `userspace/programs/device_manager/include/protocol/device.h`. The loader also gives every process the common registry grant and heap allocator through `struct process_startup_info`. A catalog request for `memory_allocator` is separate. It adds the physical-memory claim and derivation authority used by hardware drivers.

## Exit monitoring and generations

The detached monitor calls `process_wait()`, then sends a private `DM_SUPERVISOR_OP_PROCESS_EXIT` call back to the manager. The control object accepts calls only from the manager PID. Device ID and binding generation make stale monitor and retry messages harmless. Monitor and retry workers attempt private delivery four times with short delays. Exhaustion is reported and terminates the manager, which lets init restart it and activates kernel guardian cleanup for its drivers.

Exit code `DEVICE_DRIVER_EXIT_UNSUPPORTED` with a successful wait means the driver deliberately declined the device. It skips retries and proceeds to fallback. Every other exit, including zero, is treated as failure.

Before retry or fallback, `binding_exited()`:

1. Aborts unfinished builders owned by the failed generation.
2. Marks descendant bindings from devices created by that generation for stopping.
3. Waits until their monitor events report no active descendant process.
4. Removes descendant bindings and every device created by the failed generation.
5. Schedules the parent retry or selects fallback.

This prevents a restarted process from inheriting children and resources created by an earlier generation.

## Retry and fallback

Failures receive five restart attempts after the initial attempt. Delays are 250 ms, 500 ms, 1 second, 2 seconds, and 4 seconds. `DM_DRIVER_RESTART_LIMIT` is checked before scheduling another worker.

After the fifth failed restart, the current driver is added to the binding's rejected list. `binding_try_fallback()` applies the normal compatible-ID and catalog ordering while skipping rejected names. It resets the retry counter and log buffers before launching the next match. If no candidate remains, the binding enters `DM_DRIVER_UNSUPPORTED`.

An unavailable executable skips retries and proceeds directly to fallback. Failure to allocate rejection history or spawn a retry worker enters `DM_DRIVER_QUARANTINED`. Catalog replacement reconsiders these launch quarantines. A teardown quarantine instead resumes device withdrawal before another driver can start.

Driver termination requests are attempted at most three times. Failure is reported and makes the manager generation fatal rather than releasing live binding state. During orderly manager shutdown, every successfully terminated driver is also waited for before its binding is freed. A failed shutdown request is reported and the manager's exit still activates guardian cleanup.

## Captured output

The manager publishes private stdout and stderr stream objects and grants each driver `CAP_CALL | CAP_WRITE`. `dispatch_output()` associates writes with the authenticated process PID, keeps the newest 16 KiB independently for each stream, and forwards the bytes to the manager's own output with a driver and device prefix.

Allocation failure silently disables capture for that write. Captured buffers are retained across retries of the same driver and reset when switching to a fallback or reviving an unsupported binding from a new catalog. No current control operation exposes the retained bytes, wait status, or exit code. They are diagnostic state only.
