# TTY session and foreground ownership

`userspace/programs/tty_session/src/session.c` places process ownership and foreground policy in front of the terminal Stream. It is the only component that interprets the terminal interrupt Signal as a request to terminate a process.

## Startup and capability boundary

Init launches the TTY session with the terminal as standard input and grants `TERMINAL_TTY_RIGHTS`, including manage. `tty_session_run()` retains that startup grant, creates an input-space Signal and service channel, acquires the terminal interrupt Signal, and discards old terminal input.

The service advertises `io/tty@1.0/default`. Ordinary registry clients receive call and read rights. Init grants the controlling shell `TTY_SESSION_CONTROL_RIGHTS`, which add manage and delegate. The TTY session does not identify one privileged PID. Any holder of a manage grant can change foreground ownership.

The service forwards terminal dimensions, cursor, selection, and clipboard operations. Read-only metadata and clipboard retrieval require read rights. Selection and clipboard mutation plus foreground operations require manage rights. Clients never receive the underlying terminal capability.

## Input queue and reads

One detached input thread performs one-byte blocking reads from the terminal. It places bytes in a 4096-byte ring and replies to pending TTY reads. A full ring blocks that worker on `input_space_cap`, which provides backpressure from the TTY ring to the terminal Stream.

The server retains at most 64 pending reads. With no foreground child, only a manage grant can read, which lets the controlling shell consume input. With a foreground PID, only calls authenticated as that PID may read. Other callers receive unavailable.

Pending reads remain ordered. If the head belongs to a process that is no longer foreground, later requests cannot pass it. Foreground transitions reject all pending reads with unavailable before accepting input for the new epoch.

## Foreground transition

The shell uses a two-stage transition because it knows the prepared process ID before `RUN` returns process control:

1. `tty_session_begin_foreground()` supplies the prepared PID.
2. The session pauses ingestion, increments `input_epoch`, asks the terminal to discard input, rejects pending reads, records the PID, and notifies the input worker to resume before reporting success.
3. The shell delegates TTY read rights to the prepared process and starts it through the loader.
4. `tty_session_attach_foreground()` delegates process call, read, and destroy rights to the TTY owner.
5. The session verifies that the supplied process capability names the selected PID, starts a bounded process monitor, then assumes ownership after its success reply is delivered.

If launch fails after begin, the shell calls restore. `tty_session_restore_foreground()` repeats the pause and discard boundary, rejects pending calls, clears the PID, drops the retained process capability, and notifies the input worker before reporting success.

The process monitor checks the retained process every 100 ms without attempting a second exclusive join. Once the process has no threads or its capability has been invalidated, the monitor performs the same pause, discard, pending-read rejection, capability retirement, and input-resume boundary as restore. An explicit restore and the monitor are serialized, so only the transition that still owns the matching PID and capability can clear it.

## Interrupt delivery

A second detached thread waits on the terminal interrupt Signal independently of byte-ring backpressure. Interrupt generations are nonzero wrapping counters. The session ignores generations at or before the most recent discard boundary.

With no foreground child, an interrupt becomes byte `0x03` in the shell input ring. With a foreground PID, pending reads are rejected and the session calls `process_kill()` with `PROCESS_EXIT_SYSTEM_INTERRUPTED`.

An interrupt can arrive after begin but before attach. `foreground_interrupt_pending` records it and kills the process as soon as the process capability arrives. `busy_process_cap` and `retired_process_cap` prevent restore from dropping a capability while the interrupt thread is using it. `finish_process_interrupt()` then releases a retired capability or processes a pending interrupt for a replacement foreground capability.

Unavailable and bad-argument results from killing an already destroyed process are tolerated. Other kill failures are diagnostic and do not terminate the TTY session.

## Fatal failures

`fail_session()` kills the TTY process when either worker loses its terminal input or Signal path. Server receive, reply, and activity-wait failures return from `tty_session_run()`. Init monitors the process and schedules a restart.

There is no graceful service shutdown path. Process teardown cancels outstanding capability calls and removes advertisements. A restarted session begins by discarding terminal input and recording the terminal's current interrupt generation.

Continue with [concurrency and failure handling](concurrency-failures-and-tests.md) or return to the [chapter index](index.md).
