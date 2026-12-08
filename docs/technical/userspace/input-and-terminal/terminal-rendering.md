# Framebuffer terminal and rendering

`userspace/programs/terminal/` implements one framebuffer-backed terminal service. It combines a generic byte Stream, terminal metadata operations, selection and clipboard state, and privileged input-management operations.

## Framebuffer and font lifetime

Init launches the terminal with one framebuffer capability. `main()` queries its format, maps the framebuffer, validates the returned offset and size, then constructs `struct terminal`. The framebuffer capability is dropped after mapping. The Mapping capability remains owned by the process and is unmapped during normal cleanup.

`terminal_create()` accepts only the RGB memory model and validates channel masks, pitch, dimensions, and byte sizes. It loads `/boot/CommitMono.otf` through the userspace file API, initializes FreeType at 18 pixels, and derives a fixed cell size from the `M` advance and face metrics. A framebuffer too small for one cell is rejected.

The terminal allocates:

- visible cell state for every character position
- a 4096-line scrollback ring
- a tightly packed shadow surface for redraw and cursor restoration
- a 128-set, four-way glyph cache in `glyph_cache.c`
- preedit, selection, pointer, and clipboard state as needed

The framebuffer mapping, terminal object, font, cache, cells, history, and clipboard live until process exit. There is no resize or framebuffer replacement operation.

## Publication and rights

`advertise_terminal()` queries its process identity, publishes object `1`, and releases the temporary self, address-space, and main-thread grants before returning. Ordinary registry clients receive call, read, write, and delegate rights. The registry retains manage rights so init can grant `TERMINAL_TTY_RIGHTS` to the TTY session.

Read and write are generic Stream operations. Read is implemented by the terminal input subsystem and requires manage authority, which is retained by the TTY session. Write calls `terminal_write()` and returns a successful short count when rendering fails after consuming a prefix. Failure with no progress returns failed.

Metadata and clipboard reads require read rights. Selection and clipboard mutation require write rights. Acquiring the interrupt Signal and discarding buffered input require manage rights.

## Rendering state

`struct terminal` in `terminal.c` owns cursor position, saved cursor, current colors and attributes, UTF-8 decoder state, escape parser state, visible cells, scrollback, viewport, selection, preedit overlay, and pointer state. One spin lock serializes writes with text-input and pointer workers and with metadata calls.

Each cell stores one Unicode code point, foreground and background colors, and underline state. Invalid UTF-8 emits U+FFFD. Newline scrolls at the bottom, carriage return resets the column, backspace moves left, form feed clears visible cells, and tabs advance with spaces to a four-column boundary.

Glyph rasterization accepts FreeType gray and monochrome bitmaps. The set-associative cache uses a local least-recently-used timestamp. A FreeType load failure or unsupported bitmap format makes the current rendering operation fail. There is no separate fallback font.

## Escape sequences

The parser supports the implemented CSI subset in `apply_csi()`:

- relative and absolute cursor movement
- save and restore cursor through CSI and ESC 7 or ESC 8
- line and display erasure, including scrollback erasure with CSI 3 J
- SGR reset, bold color selection, underline, reverse video, default colors, and 16-color normal or bright palettes
- DEC private cursor visibility mode 25

Parameters are 16-bit and limited to 16 entries. Overflow marks the sequence invalid. Unknown or unsupported sequences are consumed and ignored. The parser does not implement a complete ECMA-48 terminal.

## Scrollback, selection, and clipboard

Every scrolled visible line receives a monotonically increasing line identity. Selection endpoints are half-open cell positions using those identities. Evicting a referenced history line clears the selection.

Pointer selection and protocol selection share the same state. Copying a selection trims trailing blank cells on each selected line and inserts newline bytes between lines. The clipboard holds at most one capability response payload. It accepts valid UTF-8 plain text and rejects NUL, most C0 controls, DEL, C1 controls, surrogates, and invalid encodings. Tab, LF, and CR are allowed.

Preedit text is drawn as an overlay and does not change retained terminal cells. A later commit enters the ordinary input byte stream. Output writes erase and redraw the overlay around cell changes.

Continue with [terminal input conversion](terminal-input.md) or [TTY foreground ownership](tty-session.md).
