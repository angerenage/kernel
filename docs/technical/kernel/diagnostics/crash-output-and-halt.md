# Crash output and final halt

`kernel_crash_finish()` performs a fixed sequence after the architecture dispatcher has filled the record:

1. Find trusted stack bounds and collect a bounded frame trace.
2. Render a readable key-value record into a static 4 KiB buffer.
3. Attempt emergency serial output of that record.
4. Encode the compact schema-v1 wire payload.
5. When a crash server URL is configured, construct and print a browser-local URL.
6. Attempt to encode and draw that URL as a QR symbol.
7. Enter `hcf_silent()` permanently.

Failures in rendering, serial output, wire encoding, URL construction, QR encoding, or framebuffer drawing are ignored. The function always reaches the final halt.

## Readable record

`kernel_crash_render()` produces lines between `--- KERNEL CRASH FRAME v1 ---` and `--- END KERNEL CRASH FRAME ---`. It includes build identity, system metadata, cause fields, optional panic fields, named registers, trace flags, and numbered addresses.

The function uses bounded `vsnprintf()` appends. Any truncation returns false rather than publishing a partial record through `kernel_crash_finish()`. Counts are clamped to the fixed register and trace capacities before iteration.

## Emergency serial output

The crash path uses `hal_serial_write_emergency()`, not ordinary `printf()`, for the rendered record and URL. Every architecture implementation requires the serial backend to have been initialized already. It performs no discovery, mapping, allocation, or lock acquisition.

Each character uses a fixed polling limit. Newlines are expanded to carriage return and newline. The implementation sets a permanent emergency-active flag before checking readiness, which prevents the ordinary serial path from competing with crash output. A timeout or unavailable backend can truncate or suppress the report without delaying the final halt indefinitely.

## Compact wire payload

`kernel_crash_encode_wire()` writes a `KCF1` header followed by compact unsigned values. The header records schema, architecture, cause, build-identity validity, register count, and trace count. It stores a decoded 20-byte Git commit when the configured string is exactly 40 hexadecimal digits and stores the GNU build ID when available.

Each numeric value uses one tag byte plus the shortest retained little-endian prefix relative to either all-zero or all-one fill. The encoder includes 16 fixed values, then the bounded register and trace arrays. It requires an output buffer of `KERNEL_CRASH_WIRE_MAX_SIZE` even though the returned encoded length is usually smaller.

This wire format is distinct from the in-memory C structure and from the readable serial record.

## URL and QR presentation

The `crash_server_url` Meson option becomes `KERNEL_CRASH_SERVER_URL`. Configuration accepts an empty value or an HTTP or HTTPS base without whitespace, quotes, query, or fragment characters.

When nonempty, `kernel_crash_format_url()` appends `/crash#v1.` and an unpadded base64url encoding of the wire payload. The fragment keeps the payload on the browser side. The kernel does not perform a network request or transmit the crash to the configured server.

`kernel_crash_qr_encode()` uses the bundled QR encoder with medium error correction. `kernel_crash_qr_draw()` accepts only a validated RGB framebuffer with 16 to 32 bits per pixel, nonoverlapping color masks, safe pitch arithmetic, and enough room for at least two pixels per module plus a four-module quiet zone.

Drawing replaces the visible framebuffer with a blue background and a centered black-on-white QR panel. If there is no configured URL, no retained framebuffer, an unsupported framebuffer layout, or insufficient display size, the QR step is skipped.

## Terminal state

The reporting CPU finishes in the architecture's silent halt loop. x86 disables interrupts and repeatedly executes `hlt`. AArch64 and RISC-V repeatedly execute `wfi`. LoongArch repeatedly executes `idle 0`.

Crash completion does not return to the exception frame, reboot the machine, persist the record to storage, or notify userspace.
