# CPU discovery and startup

CPU startup crosses three layers. Platform `_start` code establishes the bootstrap C environment, the Limine backend exposes topology and AP launch, and `kernel/src/boot/cpu_boot.c` binds each CPU to core scheduler state.

## Bootstrap entry

Limine enters `_start` from the selected platform `entry.asm`. Each backend selects the 16 KiB static BSP stack and calls `kernel_main()`:

- x86_64 disables interrupts, enables x87 and SSE state, runs `finit`, and calls C.
- AArch64 selects `SP_EL1`, masks exceptions through `DAIF`, enables FP and SIMD at EL1, and clears FP status.
- RISC-V disables supervisor interrupts and clears `sie` before calling C. Per-CPU FP and vector setup happens later in `hal_cpu_fp_init()`.
- LoongArch masks interrupts and enables FP before C because the kernel uses the hard-float ABI.

If `kernel_main()` returns, every stub parks or loops permanently.

## Topology construction

`boot_cpu_topology()` in `boot/limine/boot.c` first prepares a one-CPU fallback using `hal_cpu_boot_arch_id()`. If a Limine MP response exists, it instead requires a nonempty CPU array within both the caller capacity and the 64-CPU backend limit.

The bootstrap CPU is matched by architecture ID, not by array position:

| Architecture | Limine CPU ID | Limine BSP ID |
| --- | --- | --- |
| x86_64 | `lapic_id` | `bsp_lapic_id` |
| AArch64 | `mpidr` | `bsp_mpidr` |
| RISC-V | `hartid` | `bsp_hartid` |
| LoongArch | `phys_id` | `bsp_phys_id` |

Exactly one entry must match. Each `struct cpu_init_info` also retains Limine's `processor_id`. The BSP receives the stack range exported by its platform entry file. AP stack fields are filled later.

`kernel_cpu_boot_init()` assigns each AP a distinct 16 KiB range from the static `ap_boot_stacks[64]` array, then calls `cpu_topology_init()`. Core CPU records retain these ranges, roles, indexes, and hardware IDs.

`test/boot/topology.c` verifies BSP selection when it is not slot zero and rejects null descriptors or a response without the reported BSP. Core topology tests cover record construction. They do not exercise duplicate non-BSP hardware IDs. The boot backend does not reject those duplicates itself.

## Per-CPU binding

`kernel_cpu_boot_bind_current()` performs the common local setup:

1. `cpu_bind_current()` writes the architecture CPU-local register.
2. `hal_paging_init_local()` installs local paging state.
3. `hal_cpu_fp_init()` enables and initializes local FP and vector facilities.
4. An atomic release store records whether `cpu_current()` reads back the same pointer.

Paging or FP failure calls `hcf()` immediately. The readback flag is diagnostic only. It does not prevent later startup.

The BSP calls this function after firmware and topology initialization but before memory initialization. It then moves from the topology initializer's `CPU_STATE_PRESENT` state to `CPU_STATE_STARTING`. Interrupt setup later moves it to `CPU_STATE_ONLINE`.

## AP launch and handshake

After global scheduler initialization, `kernel_cpu_boot_start_aps()` starts APs one at a time:

1. The BSP conditionally moves the target from `CPU_STATE_PRESENT` to `CPU_STATE_STARTING`.
2. `boot_cpu_start()` fills a static `struct boot_cpu_launch` with `kernel_cpu_mp_entry`, the target `struct cpu *`, its index, and its assigned bootstrap stack top.
3. Sequentially consistent stores publish the launch-record address in Limine's `extra_argument`, then publish `limine_mp_entry` in `goto_address`.
4. Limine transfers the AP to the architecture `limine_mp_entry` assembly trampoline.
5. The trampoline masks interrupts, loads the assigned 16 KiB bootstrap stack, and calls `kernel_cpu_mp_entry()` without executing C on the bootloader stack.
6. `kernel_cpu_mp_entry()` records that its stack lies within the assigned range, binds local state, initializes the local interrupt controller, and calls `sched_start_cpu()` while local interrupts remain disabled.
7. The AP conditionally publishes `CPU_STATE_ONLINE`, enables local interrupts only after its idle thread is installed, and enters `sched_enter_idle()`.
8. A temporary periodic clock wakes the waiting BSP and gives emulators regular opportunities to run the released virtual CPU. The BSP parks between checks and allows five seconds of delivered periodic ticks for the complete ONLINE transition before starting the next AP.

The core CPU state accessors provide the synchronization for the state handshake. Conditional transitions prevent an AP that finishes late from replacing `CPU_STATE_FAILED` with `CPU_STATE_ONLINE`. The launch fields use sequentially consistent stores because Limine observes them asynchronously. The launch record and assembly offsets have compile-time layout checks. The current code has no explicit bootloader acknowledgment between the two field stores.

Before AP launch, `kernel_main()` calls `hal_cpu_prepare_smp()` when more than one CPU is present. x86_64 prepares APIC IPIs, AArch64 prepares GIC SMP delivery, RISC-V requires SBI IPI and remote-fence extensions, and LoongArch validates its IPI controller and CPU IDs. Failure is fatal.

## Failure behavior

The MP capability is reported as supported at compile time on all four current architectures even when Limine supplied no MP response. That case uses the single-BSP fallback. The message about unavailable SMP hooks in `kernel_main()` is therefore unreachable on the four configured platforms.

Clock discovery and bootstrap scheduler attachment run before AP launch. The kernel starts a temporary periodic clock that advances the handshake timeout by every elapsed interval, then stops it after all APs have either reached ONLINE or failed. An unavailable or lost temporary clock is fatal for an SMP topology because the parked BSP would otherwise lack a bounded wake source. A launch rejection, local initialization failure, or expired startup budget moves the AP to `CPU_STATE_FAILED` when it is still starting. The kernel logs the exclusion and continues with the BSP and any APs that reached `ONLINE`. Scheduler placement and remote timer delivery select only online CPUs.

The native CPU tests exercise deadline expiry, terminal failure publication, and rejection of a late online transition. The x86 in-kernel selftests verify dispatch, binding, assigned bootstrap stacks, scheduler attachment, remote work, and the successful four-CPU path under the QEMU default accelerator.

The full dependency order is in [kernel initialization](../kernel/initialization.md). Controller-specific startup is in [HAL CPU initialization](../hal/cpu-and-smp.md) and [interrupt initialization](../hal/interrupts/initialization-and-dispatch.md).
