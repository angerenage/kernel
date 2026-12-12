# Streams and standard I/O

The shared runtime exposes two I/O models. The Stream protocol is a sequential capability interface used for standard input and output. Files opened through VFS use raw filesystem file capabilities and an explicit offset stored in `FILE`.

## Stream client

`userspace/include/runtime/stream.h` defines `STREAM_OP_READ` and `STREAM_OP_WRITE`. `stream_read()` in `userspace/runtime/stream.c` performs one call, caps its response buffer at `CAP_MAX_RESPONSE_SIZE`, and returns the response byte count. A short response is successful. An empty response to a nonempty request is end of stream under the protocol contract.

`stream_write()` copies at most one capability-message payload into a temporary request. It requires the fixed response size, rejects a reported count beyond the supplied payload, and rejects zero progress for a nonempty successful write.

`display_write()` and `display_error_write()` in `userspace/system/display.c` loop over `stream_write()` until the entire buffer is accepted. `display_read()` performs one Stream read. Missing startup Stream IDs report `SYSCALL_STATUS_UNAVAILABLE`.

Each operation retains its selected Stream ID while it calls the provider. Normal replacement waits for active operations, installs the new IDs, and drops each displaced grant once. An atomic exchange variant returns the old IDs without dropping them so temporary redirection can restore the previous set. Snapshot getters return borrowed IDs that callers must finish using before another replacement.

Stream cursor sharing, provider blocking, and terminal integration are documented in [input protocols and retained event histories](../input-and-terminal/protocols-and-events.md).

## `FILE` representation

`userspace/runtime/stdio.c` defines the private `struct libc_file`. It stores:

- a kind for standard input, standard output, standard error, or VFS file
- a file capability and 64-bit offset for VFS files
- readable and writable flags
- sticky EOF and error flags
- a process-local spin lock
- a close state and active-operation count for dynamically opened files

The three standard `FILE` objects are static. They do not store the startup Stream IDs. Their operations consult the independent globals in `userspace/system/display.c`.

Each operation on a dynamically opened file first acquires a lifetime reference from the process-wide open-file registry, then locks that `FILE`. Reads, writes, seeking, and flag access on the same object are serialized. Two `FILE` objects for the same file capability have independent offsets and locks. The provider still controls serialization of the underlying object.

## Opening files

`fopen()` parses modes beginning with `r` or `w`, followed by at most one `b` and one `+` in either order. It does not implement exclusive-create or append modes. The filesystem protocol exposes writes at explicit offsets but has no atomic append operation, so modes beginning with `a` are rejected before opening a path. The shell follows the same boundary. It supports input redirection with `<` and truncating output redirection with `>`, while `>>` is reported as an unsupported operator.

Absolute paths acquire the VFS service from the registry and use the VFS client. Relative paths use the borrowed startup working-directory capability. The requested node rights contain only read and write according to the parsed mode.

For `w`, a not-found result triggers file creation and a successful open resizes the file to zero.

On success, the new `FILE` owns the returned file grant and enters the open-file registry. The temporary VFS service grant is dropped. On failure, the implementation attempts to drop both grants and frees allocated state. `fclose()` accepts only a VFS file. It marks the object as closing, rejects new operations, waits for operations that already hold a lifetime reference, removes the object from the registry, drops its grant, and frees it. Closing a standard stream sets its error flag and fails.

## Reading, writing, and positioning

`fread()` and `fwrite()` validate multiplication and offset overflow, then loop over bounded filesystem or Stream transfers. Return values count complete elements, so bytes from an incomplete final element can still have been transferred even though that element is not counted.

A zero-byte successful read sets the sticky EOF flag. Provider or framing failure sets the sticky error flag. `clearerr()` resets both. VFS reads and writes advance the local offset by the actual byte count.

`fseek()` supports `SEEK_SET`, `SEEK_CUR`, and `SEEK_END` only for VFS files. `SEEK_END` queries current file information. Seeking beyond the current end is allowed if the unsigned offset calculation is valid. `ftell()` fails when the 64-bit offset does not fit `long`.

## Buffering and POSIX surface

The current stdio layer is unbuffered. `fflush(NULL)` succeeds because there is no process-side buffered output. Flushing a valid output `FILE` serializes with its other operations and succeeds once earlier synchronous writes have returned. An input-only or closed stream fails, and an input-only stream records the sticky error flag. Durable filesystem synchronization is separate and uses the filesystem protocol where supported.

`vfprintf()` in `userspace/runtime/file_output.c` first measures the complete formatted result, allocates one heap buffer, formats into it, then writes it. Large formatted output therefore needs a same-sized temporary allocation.

## Formatted output

The shared formatter backs `printf`, `fprintf`, `sprintf`, `snprintf`, and their `va_list` forms. It supports character, string, signed and unsigned decimal, octal, hexadecimal, pointer, and literal-percent conversions: `%c`, `%s`, `%d`, `%i`, `%u`, `%o`, `%x`, `%X`, `%p`, and `%%`. The integer and string conversions accept the standard `-`, `+`, space, `#`, and `0` flags where meaningful, literal or `*` field widths, and literal or `*` precision. Integer length modifiers `hh`, `h`, `l`, `ll`, `j`, `z`, and `t` select the corresponding argument type.

`<inttypes.h>` provides the `PRI*` output macros for the exact-width, maximum-width, and pointer-sized integer types. Use them with fixed-width values instead of assuming that `uint64_t` is `unsigned long long`.

When the build enables floating formatting, `%g` and `%G` are also available. The formatter does not currently implement wide-character conversions, `%n`, positional arguments, or the remaining floating conversions. It is locale-independent and always uses ASCII digits and `.` as the decimal separator.

`read()` in `userspace/runtime/unistd.c` supports descriptor 0 only. `write()` supports descriptors 1 and 2 only. These adapters map invalid descriptors to `EBADF`, invalid buffers to `EINVAL`, and I/O failures to `EIO`. They do not expose opened VFS files as integer descriptors.

The VFS routing, raw file operations, and mount lifetime behind `fopen()` are documented in [userspace VFS](../vfs/index.md).
