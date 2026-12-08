# Portability, hardware, and boot

I want to build a system that can run on different machines and support real hardware. Portability is therefore not an afterthought. It influences kernel contracts from the start.

## Multiple architectures from the start

The system targets four 64-bit architectures: `x86_64`, `aarch64`, `riscv64`, and `loongarch64`.

In practice, `x86_64` remains the architecture I know best and for which I have real hardware. Support for the other architectures is still important beyond their immediate use. It helps prevent interfaces from being designed implicitly around the details of a single machine.

The **HAL** separates common mechanisms from their hardware-specific implementations. Portable code uses its contracts. Platform-specific backends translate operations into the available mechanisms. Their organization is described in [the code layers](layers.md).

Interfaces exposed to userspace must not depend directly on the HAL. A program using common protocols should be portable without having to redesign its logic for each architecture.

This does not mean that every platform offers the same features or guarantees. Some operations may be unavailable, and some limits depend on the hardware. The goal is to isolate differences when they do not matter to consumers, not to pretend they do not exist.

Machine topology and peripheral addresses should come from ACPI, Device Tree, or an explicit boot contract rather than from constants. The AArch64 PL011 and timer interrupt, and the RISC-V and LoongArch NS16550 bases, are discovered from firmware. x86_64 retains `0x3f8` as a legacy-PC fallback when no usable SPCR system-I/O UART description is found. Constants that define an architecture protocol, such as register offsets, MSI address encodings, or controller windows fixed by the architecture, remain in the corresponding HAL backend.

## Plan for SMP

I wanted to support **SMP** early, even though it makes the implementation and synchronization more complex.

Building a kernel around implicit single-CPU assumptions would have made SMP support harder to introduce later. Support for multiple CPUs is a necessary feature for a system intended for modern machines.

Synchronization mechanisms and primitives deserve their own technical documentation. This text only explains why these constraints were considered early.

## Avoid a permanent dependency on Limine

Limine is currently the only supported boot protocol. It makes it easier to support the target architectures and handle part of processor initialization.

However, I do not want its structures and details to become permanent contracts for the rest of the kernel. The `boot` component provides an intermediate interface intended to allow another boot backend to be used in the future.

Replacing Limine is not an immediate priority. What matters is preserving that possibility by limiting the spread of its details into other components. Dependencies that do not yet respect this separation are noted in [the code organization](layers.md).
