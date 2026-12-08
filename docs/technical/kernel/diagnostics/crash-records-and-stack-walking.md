# Crash records and stack walking

`struct kernel_crash_record` in `include/kernel/crash.h` is the in-kernel representation. It is reset before every claimed capture and is not itself the serialized format.

## Common fields

`kernel_crash_record_reset()` clears the complete structure, sets schema version 1, records the architecture and initial cause, and copies `KERNEL_GIT_COMMIT` from the generated kernel configuration.

The completed record can contain:

- Git commit and 20-byte GNU build ID
- CPU index, firmware processor ID, architecture ID, CPU count, and managed memory size
- exception code, subcode, error value, fault address, PC, SP, FP, and status register
- up to 32 named integer registers
- up to eight trace addresses and trace status flags
- panic reason and detail when the cause is panic

No FP, SIMD, vector, page-table, scheduler-queue, process, or capability state is copied into the record.

## Build identity

The linker script retains `.note.gnu.build-id` between `__kernel_build_id_note_start` and `__kernel_build_id_note_end`. `kernel/meson.build` requests a SHA-1 build ID and generates `KERNEL_GIT_COMMIT` from `git rev-parse`, with `unknown` as the fallback.

`kernel_crash_parse_build_id()` walks bounded ELF note records. It accepts only a GNU note whose name is `GNU`, type is 3, and descriptor length is exactly 20 bytes. Every aligned name and descriptor extent is checked against the supplied note range before access. Failure leaves `build_id_valid` false.

## Architecture register capture

Each exception dispatcher translates its native frame into the common fields.

| Architecture | Exception fields | PC, SP, FP, status | Saved registers |
| --- | --- | --- | --- |
| x86_64 | vector, error code, CR2 for page faults | RIP, interrupted or privilege-return RSP, RBP, RFLAGS | 15 general registers excluding RSP and RIP |
| AArch64 | ESR exception class, ISS, ESR, FAR | ELR, selected SP, x29, SPSR | x0 through x30 |
| RISC-V | decoded SCAUSE code, full SCAUSE, STVAL | SEPC, SP, s0, SSTATUS | 31 registers from `ra` through `t6` |
| LoongArch | ECODE, ESUBCODE, ESTAT, BADV | ERA, r3, r22, PRMD | all 32 GPR entries |

`kernel_crash_register_name()` maps the saved array index to stable text names for rendering. The mapping is architecture-specific and is independent of the native frame layout after the dispatcher has copied values.

## Stack-bound selection

`kernel_crash_finish()` calls `crash_find_stack_bounds()` before walking frames. It accepts only one of two known ranges:

1. The current thread's kernel stack when the recorded frame pointer lies within it.
2. The current CPU's boot stack when the frame pointer lies within that range.

No address-space lookup or fault-tolerant probing is performed. A userspace frame pointer, an alternate stack not described by these fields, or unavailable CPU and thread state produces no walkable range. The recorded instruction pointer is still retained as the first trace address when nonzero.

## Frame walking

All target toolchain files compile with `-fno-omit-frame-pointer`. `kernel_crash_walk_stack()` supports two ABI layouts:

- x86_64 and AArch64 read the previous FP and return PC starting at FP
- RISC-V and LoongArch read the pair immediately below FP

For each step the walker checks pointer alignment, subtraction safety, the complete two-word record against the selected stack range, and strictly increasing frame pointers. It copies words with `memcpy()` after validation.

`trace_count` includes the initial instruction pointer. The walk stops after eight total addresses, a zero next frame, an invalid record, or unavailable bounds. `KERNEL_CRASH_TRACE_UNAVAILABLE`, `KERNEL_CRASH_TRACE_INVALID`, and `KERNEL_CRASH_TRACE_TRUNCATED` describe why the result is incomplete. The walker does not symbolize addresses inside the kernel.
