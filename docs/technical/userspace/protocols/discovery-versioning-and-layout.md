# Discovery, versioning, and header organization

Protocol definition, service discovery, and build visibility are separate mechanisms.

A protocol header defines message layouts and rights. The registry associates a service capability with a namespace, protocol name, major version, minor version, and service name. Meson include dependencies determine which programs can compile against program-local headers.

## Registry identity

`struct registry_service_selector` in `userspace/include/runtime/registry.h` identifies one advertisement by namespace path, protocol, major version, and service name. The advertisement separately records its minor version and client rights.

`struct registry_protocol_query` requests the same namespace and protocol with an exact major version and a minimum minor version. `compatible()` in `userspace/programs/registry/src/registry.c` accepts an advertisement when names and major match and the advertised minor is at least the requested minor.

The registry comparison does not inspect message structures. Binary compatibility is a provider and client responsibility. Current protocols are experimental and are normally advertised as version 1.0. The version policy is documented in [interface evolution and versioning](../../../development/interface-evolution.md).

Version constants are usually defined beside the provider and client implementation rather than in the shared wire header. For example, loader version constants occur in `userspace/programs/loader/src/server.c` and `userspace/programs/loader/lib/program.c`. VFS constants occur in the VFS server and its consumers. The registry transports these numbers but does not centralize them.

## Direct and resource discovery

Not every protocol is advertised in the registry.

- The registry itself is bootstrapped by init and installed in startup state.
- Blob and Stream describe capability behavior independent of a named service.
- Device resources are attached to device-manager objects under names such as `block`, `transport`, or `pci_control`.
- Session and opened-node capabilities are returned by an existing protocol call and are not separately discoverable.
- Init grants selected service capabilities directly to processes before they start.

Discovery determines how the first capability is obtained. Later calls use the same transport regardless of whether that capability came from startup, the registry, the device manager, or another provider response.

## Common headers

Headers under `userspace/include/protocol/` are visible through the common userspace include path. They currently contain:

- `filesystem.h` for raw filesystem nodes
- `vfs.h` for the mount-aware namespace
- `loader.h` for prepared program loading
- `input.h` for logical input devices
- `device_manager_control.h` for catalog inspection and replacement

Generic Blob, Stream, block, and registry structures live under `userspace/include/runtime/` because the same headers also declare their client APIs. This is a source organization detail. They still define messages sent through capabilities.

## Program-local headers

Protocols used by a narrower set of components live under a program directory. Examples include terminal, TTY session, text input, keyboard aggregation, device-manager objects, PCI control, and hardware transport protocols.

Their Meson files create `declare_dependency()` objects or add the local include directory to selected targets. `userspace/programs/terminal/meson.build`, `userspace/programs/tty_session/meson.build`, and `userspace/programs/device_manager/meson.build` show this pattern.

The directory does not make a protocol private at runtime. Authority still comes from capability grants. It only limits which targets are configured to include the header without adding another dependency.

## Native layout constraints

Protocols use fixed-width integers for most externally meaningful fields, but several structures also contain C enums, `cap_rights_t`, `cap_id_t`, and ABI padding. No build step generates schemas or validates layouts between independently compiled artifacts.

All userspace programs in an image are built with the same target compiler settings from `userspace/meson.build`. The implementation therefore relies on a shared target ABI. A protocol consumer built with different enum sizing, alignment, endianness, or structure packing is not supported by the current message representation.
