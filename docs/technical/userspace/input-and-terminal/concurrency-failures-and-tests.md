# Input and terminal concurrency, failures, and tests

The services combine serialized main loops, detached capability servers, blocking waiter threads, and short spin locks. Kernel capability and Signal teardown provides the final cleanup when a service process exits.

Input manager and keyboard controller startup accepts no positional arguments or startup capabilities. Text input accepts at most one absolute layout path, while terminal accepts one framebuffer capability and no positional arguments.

## Locking and state ownership

The input manager's main thread owns discovery and upstream cursors. Its server thread reads topology and history under `input_manager.lock`. Registry and source waiters only modify atomic dirty, dead, and revision fields before sending a private wakeup.

The keyboard controller follows the same model, with a repeat thread that updates timers and appends events under `keyboard_controller.lock`. A retry thread delays manager attachment and LED retries without blocking the main loop. The main thread owns manager connection, reconciliation, and LED routing.

Text translation and controller reconnection run on the main thread. The server thread protects the retained text ring with `text_input.lock`. Per-keyboard composition state does not need that lock because the server never accesses it.

The terminal server, text worker, and pointer worker share rendered state under `terminal.lock`. The terminal-input byte ring has a separate lock. Current paths do not hold both locks while blocking. The TTY session similarly releases `session.lock` before terminal calls, Signal waits, process kills, and capability drops.

All locks are busy-wait spin locks implemented with atomic test-and-set. They provide mutual exclusion but no fairness.

## Blocking calls under locks

Terminal rendering holds the terminal lock across FreeType cache access and direct framebuffer writes. Large Stream writes therefore delay cursor, clipboard, selection, and input-overlay operations.

TTY replies to some pending reads while holding the session lock. Capability reply delivery is nonblocking at the provider API boundary, but a reply failure still removes that pending entry. Input bytes are consumed only after a successful reply.

Terminal and TTY blocking reads retain only kernel call IDs. If a caller disappears, the kernel cancels its call. Both servers drain channel lifecycle events without associating them with queued reads, so a dead entry can occupy pending capacity until input arrives or a discard occurs. A later failed reply removes that entry without consuming bytes, allowing the next queued reader to receive them.

## Failure and restart boundaries

- Input-manager registry failure, aggregation invariant failure, notification failure, or source-cleanup failure terminates the process.
- A malformed input provider is isolated through quarantine. Internal allocation or thread-creation failure terminates the manager.
- Keyboard-manager loss removes all keyboards and reconnects. Internal state, repeat-thread, or notification failure terminates the controller.
- Text input reconnects after keyboard-controller loss. Layout, translation, publication, or cleanup failure terminates the service.
- TTY worker failures kill the TTY process. Individual foreground-kill failures are logged and tolerated.

Init restarts each service process independently. The input manager and keyboard controller reconnect through registry watches. Text input and terminal workers poll.

## Resource limits

Important fixed limits include:

| Resource | Limit |
| --- | --- |
| Manager, keyboard, and text retained rings | 4096 records each |
| Maximum normalized frame | 128 records |
| Input-manager sources | 1024 |
| Keyboards | 1024 |
| Terminal input bytes | 64 KiB |
| Terminal and TTY pending reads | 64 each |
| TTY input bytes | 4096 |
| Terminal scrollback | 4096 lines |
| Terminal glyph cache | 512 entries |
| Text layout file | 1 MiB |

Event rings evict complete frames and report gaps. TTY input applies backpressure rather than evicting bytes.

## Restart limits

- No service persists state across a process restart. Sequence numbers, topology generations, source IDs, keyboard IDs, compositions, scrollback, clipboard, and foreground state are process-local.

## Test coverage

There are no focused native tests under `test/` for the shared input protocol, input manager, keyboard controller, LDML parser, text input, terminal renderer, terminal input conversion, or TTY session.

Capability, Signal, channel, process, registry, and userspace-loader tests cover underlying mechanisms but not these composed service flows. Current validation comes from provider and client-side checks in the implementations themselves. History gaps, malformed providers, reconnects, foreground races, interrupt during attach, input overflow, renderer rollback, and worker failure need dedicated coverage.

Return to the [userspace input and terminal index](index.md).
