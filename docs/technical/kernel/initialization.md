# Kernel initialization sequence

`kernel_main()` in `kernel/src/init.c` is the BSP coordinator. It does not return. Dependencies are encoded directly by call order rather than by a general initialization registry.

## Early boot and CPU binding

The first stages run on the platform BSP stack with local interrupts disabled by each entry stub:

1. `boot_init()` validates and publishes the Limine snapshot. On failure, the kernel attempts serial initialization before stopping.
2. `boot_info_get()` must return a nonempty memory map.
3. `firmware_init()` initializes each present RSDP and DTB. Either source may be absent. A present source that fails validation is fatal.
4. `hal_serial_init()` initializes normal diagnostic output after firmware discovery.
5. `kernel_cpu_boot_init()` converts Limine CPU records, assigns AP stack metadata, and calls `cpu_topology_init()`.
6. `kernel_cpu_boot_bind_current(cpu_bsp())` installs the BSP CPU-local pointer, local paging state, and FP state.
7. The BSP state becomes `CPU_STATE_STARTING`.

Firmware precedes memory and interrupts because later HAL discovery reads ACPI or Device Tree data. Topology precedes local paging and scheduler creation because these are per-CPU operations.

## Memory and hardware foundations

`kernel_init_memory()` creates a variable-length `struct pmm_memory_range` array on the BSP stack. It marks only `MEM_RANGE_USABLE` entries usable, then performs this strict order:

1. `pmm_init()` adopts usable physical ranges and the HHDM offset.
2. `address_space_init()` captures and initializes CPU paging support.
3. `heap_init()` makes dynamic kernel allocation available.
4. `dma_init()` discovers portable DMA controller descriptors and creates its registry.

Every failure is fatal. There is no rollback because no later boot path can continue without the earlier stage. Detailed ownership and page-table behavior are in the [memory subsystem](../core/memory/index.md) and [HAL paging](../hal/paging/index.md).

After memory setup, `kernel_crash_publish_system_metadata()` records crash metadata. Boot diagnostics are enabled at runtime by `debug`, `kernel.debug`, or `loglevel=debug` on the kernel command line. When enabled, the kernel prints an earlier boot snapshot before PMM setup and memory or IOMMU summaries afterward. The output and crash lifetimes are detailed in [kernel diagnostics and crash handling](diagnostics/index.md).

## Interrupts, SMP, and scheduler

The BSP next performs:

1. `hal_interrupts_init_global()` selects and initializes global controller state.
2. `hal_interrupts_init_local(cpu_current())` initializes BSP-local delivery.
3. `interrupt_init()` creates the core interrupt registry.
4. `irq_enable_local()` allows local delivery.
5. The BSP state becomes `CPU_STATE_ONLINE`.
6. For a multi-CPU topology, `hal_cpu_prepare_smp()` prepares IPI and hardware synchronization support.
7. `sched_init()` creates global and per-CPU scheduler state.
8. `hal_clock_init()` discovers the platform clock.
9. `sched_start_cpu()` attaches the BSP to its scheduler state.
10. For an SMP topology, a temporary 100 Hz clock starts before `kernel_cpu_boot_start_aps()` launches each AP and stops after every AP reaches a terminal startup state.

APs call their own local interrupt initialization and `sched_start_cpu()` before publishing `ONLINE`. Global interrupt initialization and all scheduler state, including the BSP idle thread, are therefore ready before an AP can become online. The BSP parks between AP state checks and the temporary clock supplies both wakeups and the five-second timeout budget.

See [CPU discovery and startup](../boot/cpu-startup.md), [scheduler initialization](../core/execution/scheduling.md), and [HAL interrupt initialization](../hal/interrupts/initialization-and-dispatch.md).

## Capabilities and optional selftests

`capability_init()` initializes the core capability and pending-call machinery. `kernel_capability_init()` then creates kernel providers in dependency order:

1. root memory allocator
2. DMA and interrupt providers
3. ACPI and Device Tree providers
4. x86 I/O ports on x86_64
5. serial, loader, boot-module, and boot-resource providers
6. the aggregate kernel-resources provider

The first group returns failure and makes boot fatal. The provider initializers with void return types do not report object-creation failure directly. Their resources later appear unavailable if no valid object was created. The final aggregate object must be created successfully.

When compiled and requested, selftests run in a kernel thread on the current CPU. `kernel_main()` is still executing as the BSP idle scheduler context, so it cannot join a wait queue. It repeatedly calls `sched_yield()` until `thread_is_reap_safe()`, claims the completed worker with `kthread_join()`, checks the exit code, and destroys it. The QEMU harness accepts a passing run only after reclamation is reported. Spawn, test, join, or reclamation failure is fatal.

## Clocks, tracing, and userspace

`boot_start_timer_counter()` requests 100 Hz from the clock backend initialized before AP startup. A start failure is logged, marks scheduler deadlines unavailable, and boot continues. A reported frequency of zero stops the clock, applies the same deadline policy, and also continues. `time_monotonic_init()` failure is nonfatal.

The distinction between the periodic scheduler clock and continuous monotonic time is documented in [kernel time implementation](../core/time/index.md). That chapter also records the subsystem's provisional status and current limits.

Each periodic callback supplies its elapsed interval count to the local scheduler and every other online CPU. There is one hardware callback distributing accounting rather than one independently started periodic clock per CPU. A zero count reports runtime source loss and releases armed deadline waiters.

Tracing initializes only when `kernel.trace` is enabled. Initialization and automatic-stop failure are logged. They do not prevent userspace launch.

`kernel_launch_init_process()` is required. Failure to load or start init is fatal. On success, an optional diagnostics thread is started only when boot diagnostics are enabled and a nonzero periodic frequency was recorded. The BSP then calls `sched_enter_idle()`.

## Failure classes

`boot_fail()` prints one message and calls `hcf()`. It is used for required boot facts, firmware, BSP binding dependencies, memory, interrupt setup, SMP preparation, scheduling, capabilities, requested selftests, and init launch.

Individual AP startup failure, the normal runtime periodic clock being unavailable, monotonic clock absence, tracing, and the diagnostics reporter are recoverable. The temporary clock required to bound SMP startup is not optional when more than one CPU is present. A failed AP remains visible in the topology as `CPU_STATE_FAILED` but is excluded from scheduling and remote delivery. Runtime clock absence disables preemption and timed blocking. Armed deadline waiters are released, new timed operations fail, and untimed scheduling remains available.

The orchestration path itself has no native end-to-end test. Tests cover its components, including boot publication, timed CPU state transitions, PMM and address spaces, scheduler initialization, kernel capability providers, ELF rollback, command-line serialization, and init argument decoding. In-kernel selftests exercise CPU-local setup and scheduler primitives after real platform boot. The QEMU harness also requires successful worker reclamation before it reports success.
