# Code layers and organization

The repository directories reflect a separation of responsibilities, not just a way of arranging source files. The boundaries described here represent the intended model. Some current dependencies still depart from it.

The fundamental distinction is this. **`core` implements mechanisms, `kernel` connects and exposes them, and the HAL adapts them to the hardware.** The kernel in the broad sense includes these components and several others. The `kernel/` directory is only one part of it.

## General organization

- **`base/`**: code and contracts shared by the kernel and userspace.
- **Kernel components**: `boot/`, `firmware/`, `core/`, the HAL (`include/hal/` and `platforms/`), and `kernel/`.
- **`userspace/`**: libraries, runtime, services, drivers, and applications.

`include/` organizes interfaces. It is not an execution layer. Tracing is also a cross-cutting component, currently located under `kernel/`.

## Shared code: `base/`

`base` contains self-contained algorithms, utilities, part of the libc, and definitions shared by both environments.

Some algorithms are shared even though their integration depends on the environment. The allocator is one example. Its logic is shared, but the kernel or userspace provides the functions needed to obtain memory and synchronize access.

`base` also defines part of the common language across the boundary, including syscall numbers, results, identifiers, and rights associated with capabilities. For now, these contracts live alongside shared utilities. Separating them is not currently necessary.

`base` must not depend on `core`, `kernel`, or other internal kernel components. However, some of its sources remain architecture-specific and are selected at build time.

## Kernel components

These components contribute to the same kernel executable. Their boundaries are therefore **architectural**, not binary isolation boundaries.

### `boot/`: The boot environment

`boot` hides the bootloader protocol behind interfaces intended for the kernel. Its current backend is Limine, whose organization still influences the interface.

It provides the information needed for initialization, including the memory map, loaded modules, hardware information, and processor discovery and startup. It may depend on `base`, `core`, and the HAL.

In the intended model, only `kernel` should use `boot` directly. Other components should receive the information that concerns them through their own interfaces. This is not yet fully respected. Some HAL backends and `firmware` interfaces use definitions from `boot`. See [portability and boot](portability.md).

### `firmware/`: Hardware descriptions

`firmware` is an independent component responsible for reading and validating ACPI and Device Tree descriptions. It centralizes their interpretation so other components do not need to reimplement the same processing.

It does not serve as a HAL. `firmware` interprets descriptions, while the HAL translates operations to hardware. **Both the HAL and `kernel` may use `firmware`.**

Currently, `firmware` uses `base` and some definitions from `boot`. Its initialization is triggered by `kernel`. The long-term justification for its dependency on `boot` still needs to be reviewed.

### `core/`: Fundamental mechanisms

`core` implements most of the internal logic, including memory and address spaces, the scheduler, processes, threads, capabilities, channels, signals, synchronization, interrupts, and DMA.

Its modules should remain as independent as possible and may use `base` and the HAL interfaces. Conceptually, they must not depend on `kernel`, particularly on how `kernel` exposes their operations to userspace.

`core` holds the system's logical state and provides operations that manipulate it. The HAL translates the necessary operations to hardware.

Some files in `core` still use tracing from `kernel/`. This does not make tracing a responsibility of the `kernel` layer. It is a cross-cutting component that is intended to become independent.

### HAL: `include/hal/` and `platforms/`

The *Hardware Abstraction Layer* provides portable code with interfaces independent of hardware details. Common declarations are in `include/hal/`, and implementations are in `platforms/`.

The HAL translates the logical state controlled by `core` into hardware state. It must not reimplement the policies or application-level mechanisms of higher layers.

However, it cannot be entirely stateless. Interrupt controllers, page tables, and IOMMUs require their own information. This state should remain limited to what is essential for hardware translation.

HAL interfaces should remain as independent as possible from other layers. Backends may use `firmware` to interpret hardware descriptions. They currently also use some `core` interfaces, `boot` information, and tracing. These dependencies do not all have the same status. Some still need to be reviewed, while others are deliberate exceptions described below.

### `kernel/`: Integrate and expose

`kernel` connects boot information to `core` mechanisms, initializes components, coordinates their interactions, and starts the first userspace process.

It also connects program requests to internal mechanisms, particularly through syscalls and handlers for kernel-provided capabilities.

Its main responsibility is therefore integration, **between `boot` and `core`, between `core` components, and then between `core` and userspace**. It naturally depends on these components and the interfaces required to initialize them.

The kernel must not become a client of userspace services. This rule applies to the kernel as a whole and is explained in [the kernel and userspace boundary](kernel-boundary.md).

### Deliberate exceptions to internal dependency rules

The layer model does not require indirection every time a function crosses a boundary. Some direct calls are deliberately kept when compile-time linking makes an execution path simpler and faster.

For example, HAL backends directly call `syscall_dispatch_user_frame()`, which belongs to `kernel`. The called function is known at compile time. Passing it as a callback would formally restore the dependency direction but add unnecessary indirection. This exception is accepted, and removing it is not a priority.

HAL backends currently call `kernel/crash` to record information about exceptions or fatal failures. `core` is also allowed to use this component when necessary, although it does not currently do so. These dependencies are accepted exceptions to the general architectural model.

These exceptions should not be confused with historical dependencies that still need review or with tracing. Tracing is a cross-cutting development component physically located in `kernel/`, but it does not conceptually belong to that layer.

The preference for direct calls and the tradeoffs behind it are described in [compilation and abstractions](../development/compilation-and-abstractions.md).

## Userspace: `userspace/`

`userspace` contains libraries, the runtime, protocols, services, drivers, and applications. It must not depend on the internal implementations of `core`, `kernel`, `boot`, or the HAL.

It communicates with the kernel through public interfaces shared in `base`, with the adaptations needed to invoke syscalls on each architecture.

Services define their own protocols and can evolve without modifying the kernel. The roles of the registry, device manager, and drivers are described in [userspace service discovery](service-discovery.md).

### Common userspace directories

Each directory at the root of `userspace/` has a specific role.

- **`base/`** provides userspace adaptations for functions shared in the common `base/`, particularly for the heap and display.
- **`libc/`** contains userspace-specific additions to the libc.
- **`system/`** provides low-level interfaces to the kernel and its objects, mainly as wrappers around syscalls and capabilities.
- **`runtime/`** contains helpers for common services needed by programs, such as startup, streams, the file system, the registry, and other higher-level utilities.
- **`platforms/`** contains architecture-specific parts, including syscall entry points and userspace implementations of `setjmp` and `longjmp`.
- **`lib/`** contains shared code that is used by several programs but does not belong to any particular program or the general runtime.
- **`include/`** contains common userspace headers, separated into `system/`, `runtime/`, and `protocol/`.
- **`programs/`** contains services, drivers, and applications, each of which may have its own internal organization.
- **`config/`** contains initial configurations used by services, particularly driver catalogs and system configuration.

The common **`userspace/include/protocol/`** directory is intended for protocols published in the registry. Protocols specific to one provider, including those accessed through a device resource, may be declared in `userspace/programs/<program>/include/protocol/`. This distinction describes the intended organization.

### Internal program organization

When a program has enough code to justify it, **`src/`** contains its implementation. **`include/protocol/`** describes the messages and operations it exposes, and **`include/runtime/`** describes the interfaces of the corresponding helpers.

The **`lib/`** directory, when present, mainly provides a client library for using the protocol without manually rebuilding each request. These helpers often take a capability that has already been obtained and perform the required calls.

Focused program tests are kept in **`test/`**. The project still needs a framework for testing complete userspace service interactions on the target system. See [testing and validation](../development/testing.md) for the distinction between current tests and planned infrastructure.

Other libraries, such as `userspace/lib/ata`, may also provide provider-side code. Not every program is required to have `src/`, `lib/`, and `include/` directories.

## Cross-cutting organization: `include/`

`include/` groups the headers of different components (`include/base`, `include/core`, `include/hal`, `include/kernel`, and so on). It does not represent an additional layer.

A header available in this directory is not necessarily a public interface intended for userspace. Internal `core` and HAL contracts remain specific to the kernel.

## Preserve boundaries

When a feature is added, its location should follow its responsibility. A generic mechanism belongs in `core`, hardware translation in the HAL, integration or exposure in `kernel`, and a userspace service in userspace when it can be built cleanly from existing interfaces.

These boundaries are not all perfectly respected today. The goal is to reduce unnecessary dependencies, not to impose an artificial separation when it would make the code less coherent. See the [architectural principles](principles.md).
