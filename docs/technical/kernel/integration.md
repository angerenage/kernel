# Kernel composition and syscall boundary

The `kernel/` component links the portable core, boot and firmware state, one HAL backend, kernel capability providers, syscall handlers, diagnostics, and the first-process loader into `liestra-<arch>.elf`.

Initialization sequencing is documented in [kernel initialization](initialization.md). ELF ownership and rollback are documented in [initial userspace launch](userspace-launch.md). This page focuses on the integration code that connects architecture entry to portable syscall handlers.

## Syscall entry and dispatch

Architecture trap code supplies a syscall number, six machine-word arguments, and the native return frame to `syscall_dispatch_user_frame()` in `kernel/src/syscall/user_frame.c`.

Ordinary calls are forwarded to `syscall_dispatch()` in `kernel/src/syscall/syscall.c`. Its fixed table selects handlers for capabilities, channels, process and thread lifecycle, signals, time, upcalls, and tracing. An unknown or unassigned number returns `SYSCALL_STATUS_UNKNOWN_SYSCALL` with the attempted number in the result value.

`SYSCALL_UPCALL_RETURN` is handled separately because it consumes the active saved userspace context. It requires a valid user frame and does not use the ordinary dispatch table.

Handlers that transfer user memory use the address-transfer helpers. Kernel capability handlers receive kernel-owned request and response buffers from the capability-call path. Both return the common two-word `syscall_result_t` envelope.

## Return integration

Before restoring userspace, architecture code reaches the common return path. It can:

1. consume deferred scheduler work and preempt the current thread
2. terminate a thread with actionable cancellation
3. install x86 process I/O-port permissions
4. deliver one queued userspace upcall
5. validate the final architecture frame

The ordering and architecture-specific validation are documented in [exceptions and syscalls](../hal/exceptions-and-syscalls.md) and [userspace transitions and upcalls](../hal/userspace-transitions.md).

## Kernel-provider calls

Kernel capability objects route directly to C handlers in `kernel/src/capability/`. They execute synchronously on the caller's kernel stack and return through the same syscall result path. Userspace-provider objects instead enter the channel and pending-call machinery before the caller can resume.

See [kernel capability providers](../core/capability/kernel-providers.md) and [channels and synchronous calls](../core/capability/channels-and-calls.md).

## Build boundary

`kernel/meson.build` combines kernel integration sources with the selected platform and the portable libraries. `kernel/linker.ld` defines the final executable layout. Optional selftests are linked into the same image when enabled.

Build-time options and image membership are documented in [build and test implementation](../build-and-tests.md) and [image construction](../boot/image-and-command-line.md).
