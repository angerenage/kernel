# Contracts, domains, and identities

`include/hal/interrupts.h` defines two allocation families. Fixed sources represent wired controller inputs. Message interrupts represent device-programmable writes. Both eventually produce a `struct hal_interrupt_event` consumed by `interrupt_handle_event()`.

## Source identity

`struct hal_interrupt_source` contains a domain and a number. The domain identifies one platform-defined source namespace. The number is local to that namespace. This identity describes hardware, not a CPU vector.

`hal_interrupt_source_domain_count()` and `hal_interrupt_source_domain_at()` enumerate external namespaces that firmware can assign to devices. Kernel-private timers, software interrupts, IPIs, SGIs, and PPIs are excluded even when they use the same controller.

`hal_interrupt_source_resolve()` translates a firmware controller address and local source number to the stable HAL identity. Resolution does not claim or program hardware. The current backends resolve:

- x86 ISA inputs through the platform sentinel and I/O APIC inputs through an exact MMIO base
- AArch64 SPIs through the distributor address
- RISC-V PLIC and APLIC inputs through their Device Tree register base
- LoongArch leaf inputs through the LIOINTC, PCH PIC, or PCH LPC register base

Core encodes the source as a 64-bit `interrupt_source_t`, with the domain in the high 32 bits and number in the low 32 bits. The token is an identity only. Authority comes from the Interrupts capability.

## Delivery identity

`struct hal_interrupt_event` also contains a domain and ID, but it names a delivery endpoint rather than a source. `struct hal_interrupt_delivery_range` is a half-open range of allocatable events.

The two identities may coincide, as with a GIC SPI or PLIC source. They may also differ:

- an x86 I/O APIC source receives an allocated CPU vector
- an APLIC source in MSI mode receives an allocated IMSIC ID
- a LoongArch PCH source receives an EIOINTC or HTVEC vector

Core allocates the lowest free event in the reported range. `event_allocated_locked()` checks every live interrupt and every quarantined message event, so fixed and message mechanisms sharing a delivery domain cannot receive the same endpoint.

## Target constraints

`struct hal_interrupt_source_info` reports a delivery range and one of two target policies:

- `HAL_INTERRUPT_TARGET_FIXED` requires `fixed_target`, normally the BSP
- `HAL_INTERRUPT_TARGET_ROUTABLE` lets core choose a supported CPU

`choose_source_target()` and `choose_message_target()` prefer the current CPU, then the first online supported CPU. There is no load balancing, affinity request, or later migration. The selected target remains in architecture state until destruction.

Target checks include controller topology. Examples include an x86 APIC ID that fits eight bits, a GICv2 CPU target mask, a PLIC supervisor context, an IMSIC hart file, and a LoongArch EIOINTC routeable CPU ID.

## Trigger and polarity

Fixed-source requests carry independent trigger and polarity selections. `FIRMWARE` asks the backend to retain or interpret firmware configuration. Support is controller-specific:

- PIC fallback accepts only edge and active-high semantics
- x86 I/O APIC ISA routes can derive firmware values from MADT overrides
- non-ISA I/O APIC sources require explicit values because no firmware metadata is retained
- GIC accepts firmware or explicit edge and level trigger, but only firmware or active-high polarity. Firmware mode reads the controller configuration so core follows the effective trigger mode
- PLIC requires firmware trigger and polarity because the standard controller can neither program nor report them. Core uses conservative level handling for these opaque sources
- APLIC requires explicit edge or level and high or low polarity
- LoongArch leaf controllers accept firmware or explicit settings, except PCH LPC rejects edge mode

`hal_interrupt_source_configuration_supported()` validates these combinations before core allocates an object. Initialization still revalidates the complete route.

Successful initialization leaves a fixed source masked. Deinitialization masks it again and returns the fields owned by the HAL to a platform baseline before releasing the claim. That baseline clears I/O APIC routes, GIC trigger, priority, and target fields, PLIC priority, APLIC source and target fields, and LoongArch leaf configuration. It does not re-enable firmware delivery.

## Message context

`struct hal_interrupt_message_context` identifies a message mechanism and an optional producer. Core encodes it as a 64-bit token. Current platform resolvers accept only the sentinel controller and producer values and return a context without a producer. The optional producer path is implemented in core and hosted mocks, but no current hardware backend resolves a producer-specific context.
