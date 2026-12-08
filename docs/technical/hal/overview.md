# HAL and hardware translation

The HAL is a set of direct-call interfaces in `include/hal/`. The `platform` Meson option selects one implementation from `platforms/pc_x86_64`, `pc_aarch64`, `pc_riscv64`, or `pc_loongarch64` at build time. There is no runtime architecture dispatch.

Portable core and kernel code own policy and long-lived subsystem state. HAL backends own register formats, architecture contexts, page-table encodings, controller programming, cache operations, and privilege transitions.

## Implementation map

### CPU execution

- [HAL CPU initialization and SMP support](cpu-and-smp.md) covers CPU-local binding, execution facilities, inter-processor transport, and idle operations.
- [Thread contexts and context switching](contexts-and-switching.md) covers integer and FP state, stacks, calling conventions, and scheduler handoff.
- [Exceptions and syscalls](exceptions-and-syscalls.md) covers native entry frames, dispatch, faults, syscalls, and return ordering.
- [Userspace transitions and upcalls](userspace-transitions.md) covers first entry, privilege validation, context restoration, and redirection.
- [Timers, CPU kicks, and scheduling](timers-and-kicks.md) covers periodic delivery, remote tick accounting, wake requests, and idle execution.
- [Architecture differences and test boundaries](architecture-differences.md) compares the execution backends.

### Hardware translation and delivery

- [Paging](paging/index.md) covers translation formats, address-space roots, mapping transactions, and TLB synchronization.
- [Interrupts](interrupts/index.md) covers domains, fixed and message sources, controller routing, IPIs, and core interrupt objects.
- [IOMMUs](iommu/index.md) covers firmware routing, translation spaces, source attachment, invalidation, and portable DMA boundaries.

### Small support contracts

- [Kernel time](../core/time/index.md) covers the common monotonic and periodic clock model plus all clock backends.
- [HAL support mechanisms](support/index.md) covers serial consoles, cache maintenance, x86 I/O-port permissions, and terminal halt.
- [Firmware consumers](../firmware/consumers.md) covers ACPI and Device Tree descriptions retained by HAL providers.

## Build and calling boundary

Each platform `meson.build` contributes architecture assembly and C backends to `platform_kernel_objects`. Portable code calls the selected functions directly.

Kernel C is compiled without ordinary floating-point or vector instructions. Dedicated HAL assembly saves and restores the architecture state used by userspace. Userspace build options can enable the target instruction sets recorded by the platform configuration.

HAL interfaces generally report validation, discovery, or programming failure to their caller. Operations whose failure would leave stale hardware-visible state, such as required translation synchronization, can terminate through `hcf()` instead. Each subsystem page identifies that boundary precisely.

Core ownership remains outside the HAL. Page-table roots, interrupt route state, and IOMMU contexts can contain architecture-private storage, but their publication and destruction are driven by core address spaces, interrupt objects, or DMA bindings.
