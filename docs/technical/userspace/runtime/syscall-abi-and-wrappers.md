# Syscall ABI and system wrappers

`include/base/syscall.h` defines syscall numbers, `syscall_status_t`, and the two-word `syscall_result_t`. The low-level `syscall()` declaration is private to `userspace/system/syscall.h`. Callers normally use the typed interfaces in `userspace/include/system/`.

## Architecture stubs

Every stub accepts a syscall number and six machine-word arguments, then returns a machine-word value and status.

| Architecture | Number | Arguments | Value and status | Instruction |
|---|---|---|---|---|
| x86_64 | `rax` | `rdi`, `rsi`, `rdx`, `r10`, `r8`, `r9` | `rax`, `rdx` | `syscall` |
| AArch64 | `x8` | `x0` through `x5` | `x0`, `x1` | `svc #0` |
| RISC-V | `a7` | `a0` through `a5` | `a0`, `a1` | `ecall` |
| LoongArch | `a7` | `a0` through `a5` | `a0`, `a1` | `syscall 0` |

The implementations are in `userspace/platforms/*/syscall.c`. Each inline assembly block has a memory clobber. The x86_64 stub also declares `rcx` and `r11` clobbered by the instruction.

The status distinguishes caller rejection, kernel failure, unavailability, and interruption. The value is operation-specific. It can hold a returned count, a boolean, or diagnostic detail such as a rejected argument index. The wrappers do not translate general syscall failures to `errno`.

Kernel entry, frame normalization, and return validation are documented in [exceptions and syscalls](../../hal/exceptions-and-syscalls.md).

## Direct syscalls and capability operations

`userspace/system/` contains two kinds of wrapper:

- direct syscall wrappers for channels, capability administration, signals, time, process identity, tracing, and upcall return
- typed capability-protocol clients for kernel-provided objects such as Process, Thread, Memory, AddressSpace, DMA, firmware, and interrupts

`cap_call()` in `userspace/system/capability.c` rejects an invalid capability, a missing or empty request, requests above `CAP_MAX_REQUEST_SIZE`, and invalid response buffers. It then performs `SYSCALL_CAP_CALL`. On success the syscall result value is the response byte count. The optional count is initialized to zero before validation or transport.

Capability creation, delegation, and derivation initialize optional capability outputs to `CAP_ID_INVALID` before entering the kernel. Channel creation applies the same rule to its channel and activity Signal outputs. Nonblocking channel receive helpers initialize their received flag to false and clear the event or request structure before the syscall. Callers can therefore inspect these outputs after any return without retaining values from an earlier operation. A successful call replaces the initialized value with the kernel result.

Internal typed wrappers call `cap_call_syscall()` directly after doing operation-specific validation. This avoids repeating the public `cap_call()` checks and lets fixed operations use zero response capacity. The kernel still validates user pointers and sizes.

For example, `process_get_info()` constructs `PROCESS_OP_INFO`, performs a fixed-size call, and rejects any successful response whose byte count differs from `sizeof(struct process_info_response)`. `process_run()` additionally rejects an invalid returned thread capability. These checks protect the client from a malformed provider response. They do not validate the provider's deeper state.

## Termination

`process_exit()` loops forever. It requests process exit, then requests current-thread exit if the first syscall returns, and repeats if both return. `thread_exit()` uses the same non-returning retry pattern for the thread syscall. These wrappers do not expose an error because their public contract is non-returning.

The effect of process and thread termination, including cancellation of capability calls, is covered in [blocking and termination](../../core/execution/blocking-and-termination.md) and [capability teardown](../../core/capability/concurrency-and-teardown.md).

## Time wrappers

`userspace/system/time.c` exposes yield, millisecond sleep, raw scheduler ticks, and monotonic nanoseconds as direct syscall wrappers. Their clock domains, rounding, failures, and provisional interface limits are documented in [kernel time syscalls](../../core/time/interfaces-constraints-and-tests.md).

## Trace label cache

`userspace/system/trace.c` lazily registers each `struct trace_label`. Atomic compare-and-exchange publishes the first successful ID and makes concurrent losers use the winning ID. An unavailable or invalid label registration is cached as `UINT64_MAX`. An unavailable event call also makes that label permanently unavailable for the process.

`trace_scope_open()` emits begin and marks the scope active only on success. `trace_scope_close()` emits one end for an active scope and clears the flag even if the end call fails.
