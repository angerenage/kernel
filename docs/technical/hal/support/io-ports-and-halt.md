# I/O-port permissions and halt

## x86 TSS bitmaps

`include/hal/io_port.h` exists only for x86_64. `struct hal_io_port_bitmap` contains 8,192 permission bytes for 65,536 ports plus the mandatory denied terminator byte. A set bit denies access and a cleared bit permits it.

`platforms/pc_x86_64/hal/io_port.c` provides pure bitmap construction. `hal_io_port_bitmap_deny_all()` fills the complete storage with `0xff`. `hal_io_port_bitmap_allow()` validates and clears one half-open range.

The per-CPU TSS storage and loading functions are in `platforms/pc_x86_64/hal/interrupts/interrupts.c`.

`hal_io_port_bitmap_load()` copies a supplied bitmap into the current CPU's TSS and points `iomap_base` at it. A null bitmap moves `iomap_base` to the end of the base TSS, which denies all userspace port access. The active task register already refers to this TSS, so no task-register reload occurs.

`hal_io_port_bitmap_select()` caches the bitmap pointer and generation for each CPU. It skips a copy only when both still match. Every kernel thread context switch calls `hal_io_port_bitmap_context_switch()`, which installs deny-all state and invalidates that cache before architecture assembly changes stacks.

## Cross-CPU invalidation

`hal_io_port_bitmap_invalidate_all()` serializes invalidation with `io_port_invalidation_lock`.

1. Load deny-all state on the current CPU.
2. Publish a nonzero request generation and source index.
3. Send vector `0xfd` to every other online CPU whose interrupts are ready.
4. Each target loads deny-all state and release-publishes the generation.
5. Wait for every selected acknowledgement within the shared remote relaxation limit.

IPI send failure, invalid topology, local bitmap-load failure, or acknowledgement exhaustion calls `hcf()`. The process-level permission model and capability revocation path are documented in [serial and x86 I/O ports](../../kernel/resources/serial-and-io-ports.md).

## Terminal halt interface

`include/hal/hcf.h` declares two nonreturning failure paths.

`hcf()` prints `kernel: hcf` through ordinary `printf()`, then calls `hcf_silent()`. It does not create a structured crash record.

`hcf_silent()` enters an architecture loop:

| Architecture | Loop instruction |
|---|---|
| x86_64 | disable interrupts with `CLI`, then `HLT` |
| AArch64 | `WFI` |
| RISC-V | `WFI` |
| LoongArch | `IDLE 0` |

The silent path is used after a crash report has started, by losing crash CPUs, and when recursive failure makes normal diagnostics unsafe. Invariant failures elsewhere also call `hcf()` directly. The distinction from structured panic handling is documented in [crash entry and ownership](../../kernel/diagnostics/crash-entry-and-ownership.md).

The halt interface has no recovery, reboot, firmware shutdown, or cross-CPU stop contract. Each caller terminates only its current execution path.
