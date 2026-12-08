# RISC-V and LoongArch controllers

## RISC-V controller selection

The RISC-V backend can expose PLIC domain 1 and APLIC domain 2 at the same time. Discovery is lazy and Device Tree only. Supervisor external interrupt handling tries IMSIC, direct APLIC, then PLIC.

### PLIC

`plic_probe()` accepts one compatible PLIC node, records supervisor contexts from `interrupts-extended`, maps priority, enable, threshold, and claim pages, disables every source in every context, and sets each threshold to zero.

Each PLIC source has a singleton delivery event in the PLIC domain. Initialization validates every context register before disabling the source in all known contexts, assigns priority 1, and records one target context. Trigger and polarity must remain firmware-defined. The source state does not mark PLIC inputs as edge-triggered because the standard controller cannot report that property, so core masks them until Signal completion. Teardown masks the selected context and resets priority to zero.

The handler claims one source, dispatches it, disables it in the current context if unhandled, then completes by writing the claim ID back.

### APLIC

`aplic_probe()` selects one supervisor APLIC. Direct mode records supervisor IDC indexes. MSI mode requires the selected IMSIC as `msi-parent`. It disables all inputs, enables the domain, selects direct or MSI delivery, and enables direct IDCs where present.

APLIC requires explicit trigger and polarity. Initialization programs rising edge, falling edge, high level, or low level. Direct mode targets a hart IDC and delivers the source number. MSI mode targets an IMSIC hart index and a core-allocated IMSIC ID, then synchronously enables that ID on the target. A failed IMSIC enable restores the prior source and target registers. Teardown disables the route and clears both registers.

Direct delivery reads `CLAIMI` and masks an unhandled source. MSI delivery first arrives through IMSIC. `riscv64_aplic_handle_message_id()` scans configured sources for the matching hart and ID, masks the source, and reasserts pending state for a level source before core dispatch.

### IMSIC

`imsic_probe()` selects one supervisor IMSIC group with 63 through 2047 IDs and no group-index layout. Each hart receives a message page separated by the guest-index stride. The public range is IDs 1 through `num-ids`.

Software shadow bitmaps hold enabled and pending-clear state per CPU. Remote changes require an accepted target kick and wait for an applied generation with a finite guest-progress budget. Applied-generation comparison follows serial arithmetic across counter wrap and accepts a newer applied generation when concurrent changes are coalesced. The external handler consumes one top ID with `STOPEI`, lets APLIC process it if applicable, then dispatches the IMSIC event.

The public RISC-V HAL dispatch is in `platforms/pc_riscv64/hal/interrupts/interrupts.c`. Controller discovery and delivery are split across `plic.c`, `aplic.c`, and `imsic.c`. The native external path calls `riscv64_imsic_handle_external_irq()`, `riscv64_aplic_handle_external_irq()`, and `riscv64_plic_handle_external_irq()` in that order.

## LoongArch controller graph

LoongArch discovery builds a graph from Device Tree or MADT. Device Tree is preferred, and its partial state is cleared before MADT fallback. Initialization fails without publishing the graph when neither source describes a usable external controller. Leaf fixed controllers are LIOINTC, PCH PIC, and PCH LPC. Delivery may pass through HTVEC or EIOINTC before reaching CPU hardware inputs. PCH MSI, AVEC, and RedirectINT provide message delivery.

### Fixed controllers

LIOINTC sources use singleton LIOINTC delivery IDs and a fixed BSP target. Reserved LIOINTC inputs carry HTVEC cascades and cannot be claimed. LIOINTC programs edge and polarity bits when explicit values are requested.

PCH PIC sources can allocate any free vector from the EIOINTC range. With EIOINTC they are routable to an interrupt-ready CPU whose architecture ID is below 64. With legacy HTVEC they use the fixed BSP target. Initialization masks and clears controller state, enables HT-MSI output, programs the vector, trigger, polarity, and EIOINTC destination. Fixed leaf teardown keeps the source masked and returns its programmable fields to the platform's level, active-high, fixed-target baseline.

PCH LPC inputs use singleton LPC delivery IDs and a fixed target. Edge mode is rejected. Unmasking a child also unmasks its reserved parent PCH PIC cascade. The parent input itself cannot be claimed.

### Delivery controllers

EIOINTC routes vectors by core and node, clears pending ISR bits, dispatches events, and masks an unhandled PCH leaf. HTVEC groups 256 vector bits behind LIOINTC cascades. It dispatches and clears each bit, then masks an unhandled leaf. Direct LIOINTC delivery reads per-core status and disables unhandled bits. LPC dispatch clears its pending bits after child delivery.

### Message controllers

PCH MSI exposes the firmware vector range and routes it through EIOINTC or HTVEC. Direct AVEC is selected when the CPU feature exists and the PCH message address supports its encoding. Its eight-bit vector namespace reserves IDs 0 through 15 and exposes the remaining 240 delivery IDs from 16 through 255. It encodes vector and CPU in the write address and drains `CSR.IRR` until invalid.

When RedirectINT is also available, the same AVEC delivery range uses redirect domain 2. Initialization allocates a 65536-entry redirect-table index and a 64-byte GPID below 48-bit physical address space. It returns a redirect write address and the table index as data. Deinitialization disables the GPID, clears the table entry, submits an invalidation command with a bounded spin, then frees the GPID and index.

Controller register updates share `loongarch64_controllers_lock`, which disables local interrupts. Controller storage allocated for RedirectINT persists after initialization and has no global teardown path.

The LoongArch HAL wrapper is `platforms/pc_loongarch64/hal/interrupts/interrupts.c`. `controllers.c` performs discovery and dispatches the controller graph through `loongarch64_interrupt_controllers_handle()`. Leaf and delivery behavior is divided among `liointc.c`, `pch_pic.c`, `pch_lpc.c`, `htvec.c`, `eiointc.c`, and `avec.c`.
