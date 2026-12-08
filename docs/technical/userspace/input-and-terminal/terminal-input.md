# Terminal input conversion

`userspace/programs/terminal/src/input.c` connects retained input services to the terminal's readable byte Stream. It has separate text and pointer workers so pointer discovery does not block keyboard input.

## Worker startup and reconnect

`terminal_input_create()` allocates a 64 KiB byte ring and creates interrupt and capacity Signals. `terminal_input_start()` starts joinable text and pointer threads. The server retains their thread capabilities and cancels and joins them during normal cleanup.

Each worker repeatedly acquires its service through the registry, verifies selector, owner, and exact rights, reads metadata, acquires the event Signal, and starts its cursor at the current newest sequence. Events retained before connection or reconnection are skipped.

Unavailable services and lost grants cause a 100 ms retry. A worker that cannot continue outside normal shutdown terminates the terminal process so init can restart the complete service.

## Text frames to bytes

The text worker reads complete text-input frames. A gap clears the preedit overlay and local composition identity. `process_text_events()` reconstructs chunked action text and handles:

- reset by clearing matching preedit state
- preedit by replacing or removing the terminal overlay
- commit by appending UTF-8 bytes unless a key action already handled the frame
- logical keys by emitting terminal control bytes or escape sequences

Delete-surrounding actions are ignored because a sequential terminal Stream cannot express edits around an application cursor.

Cursor and function keys use legacy xterm-style sequences where available. Modified nontext keys and modified text shortcuts use CSI-u. Alt text can use an ESC prefix. Control plus a supported ASCII label maps to the conventional control byte.

Control-C first tries to copy the current terminal selection. A successful copy consumes the key. With no selection or when copying fails, it increments a nonzero interrupt generation and sends that value through the coalesced interrupt Signal. Control-V pastes the terminal clipboard after dropping control bytes. Clipboard paste is not bracketed-paste encoded.

## Byte buffering and blocking reads

`terminal_input_read()` services data immediately when the ring is nonempty. Otherwise it retains the call ID and requested size in a 64-entry pending-read queue. Publication waits on the capacity Signal until a complete byte batch fits, appends it, then replies to queued reads and consumes the returned bytes. Reads and discards notify blocked publication after releasing capacity.

The TTY session is the only service granted manage authority and terminal Stream reads require that authority. Ordinary terminal clients can still query metadata and clipboard state without consuming the shared input cursor.

`TERMINAL_OP_DISCARD_INPUT` empties the ring, replies unavailable to every pending read, and returns the current interrupt generation. The TTY session uses this boundary before changing foreground ownership.

## Pointer frames

The pointer worker reads directly from the input manager. It accepts pointer-class relative X and Y axes, vertical wheel movement, and the primary button. Values from one source and one frame are accumulated before applying them.

Wheel movement scrolls three terminal lines per input unit. Relative motion clamps the software cursor to the framebuffer. Primary-button press starts a selection, motion updates its focus, and release completes it. Source removal, reset, or a history gap cancels the active pointer gesture.

The terminal does not consume absolute pointer axes, horizontal scrolling, secondary buttons, touch, or game-controller input.

Continue with [TTY session and foreground ownership](tty-session.md) or [failure handling and tests](concurrency-failures-and-tests.md).
