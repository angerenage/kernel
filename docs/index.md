<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/liestra-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/liestra-light.svg">
  <img alt="Liestra" src="assets/liestra-light.svg" width="224">
</picture>

# Project documentation

The documentation has three layers. Architecture pages explain the system model and intended boundaries. Development pages describe project-wide implementation practices. Technical pages document behavior verified in the current source.

Architectural intent is not an implementation guarantee. When a conceptual page and a technical page differ, the technical page describes what the code currently does.

## Architecture

- [Architectural principles](architecture/principles.md) introduces the pragmatic microkernel model and its main tradeoffs.
- [Code layers and organization](architecture/layers.md) defines directory responsibilities and dependency direction.
- [Kernel and userspace boundary](architecture/kernel-boundary.md) explains the division of mechanism, policy, and authority.
- [Capability model](architecture/capability-model.md) describes identity, rights, derivation, revocation, and calls.
- [Service and device discovery](architecture/service-discovery.md) explains registry and device-manager roles.
- [Isolation and resilience](architecture/resilience.md) covers failure containment and supervision goals.
- [Portability, hardware, and boot](architecture/portability.md) describes the HAL, firmware, boot, and architecture model.

## Design and development

- [Compilation and abstractions](development/compilation-and-abstractions.md) covers build-time selection and reuse patterns.
- [Control flow and C extensions](development/control-flow.md) records accepted language and cleanup conventions.
- [Resources, allocations, and errors](development/resources-and-errors.md) explains ownership and failure policy.
- [Interface evolution and versioning](development/interface-evolution.md) describes compatibility expectations.
- [Testing and validation](development/testing.md) explains native tests, kernel selftests, and automated checks.

## Current implementation

The [technical documentation index](technical/index.md) is the entry point for source-grounded subsystem documentation. Its [system reading paths](technical/reading-paths.md) connect the subsystem chapters around common execution paths. Each subsystem index remains the authoritative map for its own focused mechanism pages and adjacent boundaries.
