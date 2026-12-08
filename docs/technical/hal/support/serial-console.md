# Serial console

## Shared interface

`include/hal/serial.h` defines one global early console.

- `hal_serial_init()` discovers and prepares it, may be called repeatedly, and reports whether a console is ready.
- `hal_serial_available()` reads the published readiness state.
- `hal_serial_write_char()` uses the normal bounded write path for one character.
- `hal_serial_write()` transmits one serialized byte range and reports incomplete output.
- `hal_serial_write_emergency()` uses only already-published state and a bounded poll loop.

`kernel_main()` initializes firmware first, then calls `hal_serial_init()`. If boot normalization itself fails, it attempts serial initialization before reporting the fatal error, although firmware-dependent backends may have no discoverable console at that point.

Normal kernel `printf()` output reaches `hal_serial_write()` through `kernel/libk/stdio/display.c`, which builds bounded chunks and inserts carriage return before newline. The raw serial capability calls the same HAL function directly and does not add line-ending conversion.

## Normal and emergency ownership

Each backend publishes `serial_ready` with release semantics. One bounded atomic lock serializes normal discovery, early mapping, initialization, and complete byte-range writes. Lock acquisition and each transmitter wait permit at most 1,000,000 iterations. Failure releases the lock and returns false. Normal writers also stop when emergency mode becomes active.

Emergency output first sets `serial_emergency_active`. It refuses to initialize, discover, or remap hardware. It requires the console to have been ready already and polls each byte at most 1,000,000 iterations. It converts newline to carriage return plus newline and returns false on the first timeout.

This separation lets crash output avoid heap allocation, paging changes, normal-output locking, and an unbounded device wait. Emergency takeover is visible to a normal writer before each hardware write. The crash caller and final halt behavior are documented in [crash output and final halt](../../kernel/diagnostics/crash-output-and-halt.md).

## x86_64

`platforms/pc_x86_64/hal/serial.c` accepts ACPI SPCR interface types 0 through 2 only when the GAS describes system I/O with zero register offset. It validates an eight-port 16-bit range. If no supported SPCR is selected, it uses legacy COM1 at port `0x3f8`.

The legacy fallback programs 38,400 baud, eight data bits, no parity, one stop bit, and FIFO mode. An SPCR-selected port preserves firmware configuration. Transmit readiness is line-status bit 5.

No paging is required because the backend uses port instructions.

## AArch64

`platforms/pc_aarch64/hal/serial.c` accepts an enabled PL011 selected by Device Tree stdout or the first `arm,pl011` device. It falls back to an ACPI SPCR PL011 system-memory address.

Before ordinary paging is available, `serial_map_uart_identity()` can construct a fixed static TTBR0 hierarchy and identity-map the containing 2 MiB block as device memory. After the kernel paging space exists, `serial_map_uart_direct()` maps the containing 4 KiB page in the direct map when it is absent. Later access prefers the direct mapping.

Initialization sets the PL011 UART and transmit enable bits while preserving other control state. Transmit waits for the FIFO-full bit to clear.

## RISC-V

`platforms/pc_riscv64/hal/serial.c` accepts byte-wide, unshifted NS16550-compatible Device Tree nodes selected through stdout or compatible lookup. It falls back to an ACPI SPCR system-memory address with interface type 0 through 2.

The backend reads the active `satp` mode and walks the current Sv39, Sv48, or Sv57 hierarchy. It uses up to four static page-table pages to install the missing direct-map path and a 4 KiB read-write leaf. Existing intermediate leaves are rejected. Initialization preserves firmware baud and line settings.

Transmit waits for the NS16550 transmitter-holding-register-empty bit.

## LoongArch

`platforms/pc_loongarch64/hal/serial.c` uses the same restricted NS16550 discovery rules as RISC-V. Physical addresses must fit below the 60-bit direct-mapped-window limit.

`serial_enable_uart_window()` installs the PLV0 DMW0 mapping on each CPU that accesses the console. The shared physical base and ready state are global, while the direct-map window CSR is CPU-local. Initialization preserves firmware configuration.

## Firmware boundary

Selected SPCR tables and Device Tree console nodes are reported through the HAL consumed-description hooks. The firmware capability providers then hide those descriptions from generic userspace access. See [HAL firmware consumers](../../firmware/consumers.md).
