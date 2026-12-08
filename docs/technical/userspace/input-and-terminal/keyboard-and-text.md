# Keyboard state and text translation

The keyboard controller consumes the aggregate input service and publishes layout-independent keyboard state. Text input consumes that state and publishes layout-resolved Unicode actions.

## Keyboard-controller attachment

`keyboard_controller_initialize()` in `userspace/programs/keyboard_controller/src/keyboard_controller.c` publishes `input/keyboard@1.0/default`, watches the input-manager service, and starts registry, repeat, and capability-server threads.

`connect_manager()` verifies the acquired selector, owner, and exact rights. A new manager PID causes every existing keyboard to be removed before the replacement is attached. One waiter thread blocks on the manager event Signal. Metadata and Signal acquisition failures schedule a new connection attempt after 100 ms.

`reconcile_keyboards()` enumerates an exact manager topology generation. It accepts only sources with keyboard device class and at least one unique key descriptor. It copies lock-indicator output descriptors and rejects a source when their count exceeds the source's atomic output limit. Rejected source IDs remain quarantined until that aggregate source disappears.

Each accepted source receives a nonzero controller-local keyboard ID. Add and removal records change the keyboard topology generation.

## Physical key state

`process_key_frame()` ignores non-key controls and duplicate state transitions. For a real transition it updates the per-keyboard pressed bitmap, press order, modifier mask, and lock mask. Lock keys toggle on press. Every output event in the frame receives the final modifier and lock state after all transitions in that upstream frame.

`KEYBOARD_OP_READ_STATE` returns an atomic snapshot with sorted pressed key codes. Enumeration requires an exact topology generation, while state reads use a keyboard ID and the shared controller lock.

An input-manager source reset clears pressed state and repeat state but preserves locks. An aggregate history gap clears locks too because the controller can no longer reconstruct whether a lock press was missed.

## Repeat and lock indicators

The most recently pressed repeatable key becomes active after a 500 ms delay. A detached repeat thread wakes in 10 ms quanta and publishes repeat events at a nominal 33 ms interval. Modifiers, lock keys, Pause, and Print Screen do not repeat. Releasing the active key selects the most recently pressed remaining repeatable key and applies a new full delay.

Lock changes mark LED output dirty. `process_led_outputs()` sends one atomic output batch through the input manager. An unavailable result schedules delayed manager reconciliation. Other provider errors are logged and retain dirty state. A detached retry timer wakes the main loop after 100 ms, so persistent output failure does not create an immediate retry loop.

## Text-input startup

`text_input_initialize()` in `userspace/programs/text_input/src/text_input.c` loads the configured absolute layout path, creates its retained ring and service channel, and starts the server thread. It does not advertise immediately.

`text_input_run()` polls for `input/keyboard@1.0/default` with a 100 ms retry delay. After connection it enumerates the current keyboards, starts at the keyboard controller's newest sequence, and advertises `input/text@1.0/default` once at least one keyboard exists. It withdraws that advertisement when the last keyboard disappears, history is lost, or the controller disconnects. A later keyboard addition advertises the same service again.

Controller loss publishes a reset for every known text source, drops the controller grants, clears composition state, waits 100 ms, and reconnects. Historical keyboard events before each connection are deliberately skipped.

## LDML layout subset

`text_layout_load()` in `layout.c` accepts an absolute file up to 1 MiB and parses a restricted LDML Keyboard 3 document with `conformsTo` 45 through 48. It supports:

- `us` and `iso` four-row forms
- at most 512 key definitions and 32 layers
- 64 combinations of Shift, Caps Lock, left and right Alt, and left and right Control
- literal Unicode values and `\u{...}` escapes
- at most 256 literal simple transforms
- normalized transform context and output limited to 64 bytes

Meta modifiers suppress layout output. Space, Tab, Enter, keypad operators, and Num Lock keypad digits use built-in mappings. A French locale prefix selects comma for the keypad decimal key.

The parser does not implement arbitrary LDML regex transforms, fallback layers, or every LDML element. Unsupported elements or duplicate state assignments make initialization fail.

## Translation and composition

Each keyboard gets a text source ID and independent transform context. `translate_key()` publishes a logical key action for press, release, and repeat. A mapped non-release key can add a preedit or commit action in the same frame.

A transform prefix creates or updates a nonzero composition ID and publishes the complete preedit. Completing an active composition publishes an empty preedit to clear the overlay, followed by committed NFC text. Escape or Backspace clears an active transform context. Its logical key action remains in the same frame for the consumer to handle.

Text larger than the 32-byte record payload is split at UTF-8 boundaries. `TEXT_INPUT_EVENT_FLAG_TEXT_END` terminates one action and `FRAME_END` terminates the complete group. All actions in a frame must share source and timestamp. Frames are limited to 128 records.

Keyboard removal, reset, and history gaps publish text reset records so consumers can discard provisional composition state.

Continue with [terminal input conversion](terminal-input.md) or [protocol event semantics](protocols-and-events.md).
