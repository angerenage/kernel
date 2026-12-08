# Userspace input and terminal services

The interactive input path is a chain of userspace services. Hardware providers advertise logical input devices. The input manager validates and aggregates them. The keyboard controller adds keyboard state, lock handling, and repeat. Text input applies a configured layout. The framebuffer terminal converts text and pointer events into a byte stream and rendered cells. The TTY session controls which process may consume that stream.

## Implementation map

- [Protocols and retained event histories](protocols-and-events.md) describes service identities, rights, sequence cursors, frames, topology generations, Signals, and generic Streams.
- [Input manager aggregation](input-manager.md) follows discovery, source validation, attachment, event normalization, output routing, quarantine, and removal.
- [Keyboard state and text translation](keyboard-and-text.md) covers keyboard topology, state, repeat, LEDs, LDML layouts, composition, and reconnect behavior.
- [Framebuffer terminal and rendering](terminal-rendering.md) describes framebuffer ownership, font and cell state, Stream writes, escape processing, scrollback, selection, and clipboard state.
- [Terminal input conversion](terminal-input.md) follows text and pointer consumption, terminal escape generation, buffering, interrupt notification, and reconnect behavior.
- [TTY session and foreground ownership](tty-session.md) covers input forwarding, blocking reads, foreground transitions, process capabilities, Control-C, and metadata forwarding.
- [Concurrency, failure handling, and tests](concurrency-failures-and-tests.md) records locks, worker lifetimes, cleanup boundaries, implementation limits, and test coverage.

## Boundaries

The shared logical input protocol is defined in `userspace/include/protocol/input.h`. HID and PS/2 providers implement that boundary, but their hardware transports are outside this chapter.

The terminal is not a kernel console and the TTY session is not a kernel terminal discipline. Both are ordinary userspace capability providers. Process startup and restart ordering are documented in [program loading and supervision](../program-loading/index.md). Registry behavior is documented in [userspace service registry](../registry/index.md).
