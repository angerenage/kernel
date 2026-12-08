# Kernel integration

The kernel integration layer orders boot-time subsystems, exposes kernel providers through capabilities, loads the first process, and then leaves each CPU in scheduler-managed execution.

## Implementation map

- [Boot implementation](../boot/index.md) covers the Limine handoff, CPU discovery, image construction, and command line before `kernel_main()`.
- [Initialization sequence](initialization.md) gives the exact BSP and AP ordering, dependencies, state transitions, and fatal versus recoverable failures.
- [Kernel resource providers](resources/index.md) covers the bootstrap resource directory, boot modules, framebuffer, serial, and x86 I/O-port authorities.
- [Initial userspace launch](userspace-launch.md) follows module lookup, ELF validation and mapping, initial capability grants, argument transfer, and thread start.
- [Kernel diagnostics and crash handling](diagnostics/index.md) covers crash ownership, architecture records, stack walking, emergency output, boot diagnostics, and observability boundaries.
- [Integration and syscall boundary](integration.md) remains the overview of kernel-owned integration and syscall dispatch.

Subsystem internals remain in the [core memory](../core/memory/index.md), [execution](../core/execution/index.md), [capability](../core/capability/index.md), and [HAL](../hal/overview.md) chapters.
