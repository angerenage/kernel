# x86_64 and AArch64 controllers

## x86_64 controller graph

The x86 backend combines the legacy PIC, one LAPIC per CPU, and zero or more I/O APICs. `hal_interrupts_init_global()` always remaps and masks both PICs. `apic_probe_isa_irqs()` parses MADT I/O APIC entries, interrupt-source overrides, and a LAPIC address override. It maps each I/O APIC, masks every redirection entry, and rejects duplicate controller addresses or ambiguous ISA routes.

Source domain 0 represents ISA IRQs 0 through 15. IRQ0 is reserved for the clock and IRQ2 for PIC cascade, so neither is claimable. I/O APIC controllers receive domains starting at 1. An I/O APIC input already used by an ISA route resolves back to its domain-0 identity and cannot also be claimed through the controller domain.

Routable sources allocate vectors 48 through 127. PIC fallback keeps the fixed legacy vector `32 + IRQ` and fixed BSP target. I/O APIC initialization programs destination APIC ID, trigger, polarity, vector, and the mask bit under the I/O APIC lock. Target APIC IDs are limited to 255. Teardown masks the input and clears its destination, vector, trigger, and polarity fields.

PIC IRQ7 and IRQ15 spurious handling reads the ISR. LAPIC vector 255 is the spurious vector. EOI selection distinguishes PIC legacy vectors from I/O APIC IRQ0 and later APIC vectors.

x86 MSI exposes vectors 48 through 127 and 129 through 252. Vector 128 is the syscall gate. Vectors 253 and 254 are reserved for I/O-bitmap invalidation and scheduler wakeup. MSI initialization only composes address and data. It cannot disable a device after allocation.

Important functions are `hal_interrupt_source_init()` in `platforms/pc_x86_64/hal/interrupts/interrupts.c`, `apic_route_ioapic()` in `apic.c`, and PIC mask, spurious, and EOI helpers in `pic.c`.

## AArch64 controller selection

`aarch64_gic_init_global()` selects GICv3 whenever firmware describes a version 3 distributor. It otherwise discovers GICv2 through Device Tree or ACPI. Public source enumeration contains only SPIs from ID 32 to the implemented controller limit below 1020. The firmware-described virtual-timer PPI and kernel-selected scheduler SGI 1 remain private.

Both versions start by disabling inherited firmware SPI enables. Local initialization disables inherited SGI and PPI enables, configures the scheduler SGI, installs priority masks, and enables the non-secure interrupt group used by the kernel.

## GICv2

GICv2 uses the distributor and memory-mapped CPU interface. It discovers each CPU interface's one-bit target mask from banked `ITARGETSR`. SMP preparation rejects more than eight target interfaces and requires a valid mask when more than one CPU exists.

SPI initialization disables the ID, selects the kernel group, optionally programs edge or level trigger, sets priority `0x80`, writes the target mask, and leaves the ID disabled. Firmware trigger mode reads the effective controller bit. Active-low polarity is not supported. Local PPIs use firmware trigger and must be configured from the target CPU. Fixed-source teardown returns trigger, priority, and target fields to the masked GIC baseline.

The handler reads `GICC_IAR`, recognizes scheduler SGI 1 and the virtual-timer PPI recorded by the clock HAL, dispatches other IDs, disables unknown sources, then writes `GICC_EOIR`.

GICv2 MSI uses one V2M frame found through Device Tree or MADT. The frame's typer supplies a contiguous SPI range. Initialization programs that SPI in the distributor and returns frame offset `0x40` with SPI data.

## GICv3

GICv3 enables affinity routing and Group 1 at the distributor. Per-CPU setup finds the redistributor by affinity, wakes it with a bounded wait, enables `ICC_SRE_EL1`, disables inherited local enables, and configures system-register delivery.

SPI routing writes `GICD_IROUTER` from the target architecture ID. SGIs and PPIs use the target redistributor. Firmware trigger mode reads `ICFGR` from the applicable distributor or redistributor. Disable operations wait up to 100000 reads for the distributor or redistributor RWP bit. A timeout returns failure.

The handler reads `ICC_IAR1_EL1`, consumes spurious IDs without EOIR, dispatches valid IDs, disables unknown IDs, then writes `ICC_EOIR1_EL1`.

GICv3 supports only Message Based Interrupts described by `msi-controller` and `mbi-ranges`. It does not implement an ITS or LPIs. Allocation validates nonoverlapping SPI ranges, configures an edge-triggered SPI, routes it to one CPU, enables it, and returns `GICD_SETSPI_NSR` or the `mbi-alias` address.

The shared GIC contract and version selection are in `platforms/pc_aarch64/hal/interrupts/gic.c`. GICv2 distributor, CPU-interface, V2M, and IRQ handling are implemented there by `aarch64_gic_init_global()`, `aarch64_gic_init_local()`, and `aarch64_gic_handle_irq()`. GICv3 redistributor, system-register, MBI, and IRQ handling are in `gicv3.c`, including `aarch64_gicv3_init_local()` and `aarch64_gicv3_handle_irq()`.
