# The conceptual capability model

Capabilities are one of the system's most important mechanisms. I started from existing capability models without trying to reproduce an academic definition exactly. Instead, I built a mechanism suited to the project's resources, permissions, and communication needs.

This document describes the intended properties of the model. Internal structures, synchronization, and exact syscall paths will be covered by the technical documentation.

## Separate identity from authority

Capabilities have **global identifiers** and are associated with specific processes. Among other things, a global identifier makes delegation easier by avoiding conflicts between different local identifier spaces.

**Knowing a capability identifier does not grant the right to use it.** The kernel maintains authority relationships and checks that each process has the rights required to perform the requested operation.

An identifier can therefore be sent in messages like ordinary data. Simply receiving it does not delegate anything. Transferring authority requires an explicit kernel operation that checks the rights and relationships between capabilities.

This does not prevent a process from deliberately delegating its rights to another, or a compromised program from using authority already held by the process it controls. The intended guarantee is more specific. **Leaking an identifier alone must not transfer authority.**

## One call mechanism, two provider types

A capability can represent an object provided either by the kernel or by a userspace process.

In both cases, its consumer uses the same call and return mechanism. The kernel handles a request for one of its own objects directly. When a userspace process provides the object, the kernel forwards the request to that process.

The internal handling differs, but the client does not need two APIs based on where the implementation lives. A userspace service can therefore expose an interface similar to that of a kernel object.

This uniformity must be preserved even if the two execution paths are optimized differently. It is one of the features that allows resources to be composed without making their consumers depend on the nature of the provider.

## Separate transport from protocols

Capabilities define the communication and authority control mechanism. They do not define the meaning of the messages being exchanged.

The kernel provides IPC transport and the required checks. Operations, structures, and data specific to a service belong to its **protocol**.

Programs can therefore create and evolve their protocols independently of the kernel. Some become common interfaces and deserve particular care, while others remain specific to a small number of programs.

A protocol can be adopted and then gradually replaced without changing the fundamental communication mechanism. [Userspace services](service-discovery.md) rely on exactly this separation between discovering a provider and using its protocol.

## Derive resources without requiring a relay

The capability mechanism can represent a more specialized resource or a resource supplied by another provider. A provider can publish a grant for one of its objects with an authorized parent grant on a different object. The new grant has its own rights and routing identity. Full revocation follows the parent link, but use authorization and rights reduction do not cross it. Delegation remains the transfer of authority on the same object.

**This is not automatic.** The kernel provides the necessary mechanisms, but the protocol and provider must support the creation of a restricted view. If the protocol defines no operation for obtaining such a view, another service cannot simply invent one. It must provide an intermediate object and relay the calls itself, or evolve the protocol.

The partition driver illustrates how this works. When it finds a partition, it uses the `SLICE` operation in the block device protocol to ask the provider for a capability limited to the corresponding block range. It can then pass this capability to the device manager to declare a new device. A file system can use the slice as a block device without knowing about the full disk.

The partition driver therefore does not need to relay every read and write. The original provider continues to receive calls directly because it created and recognized the new view itself.

This does not make intermediaries unnecessary. Some services genuinely need to interpret or transform requests, or maintain their own state. Derivation simply makes it possible **to avoid an extra IPC hop when the protocol allows a new view of the resource**.

## What the model does not guarantee

Authority verified by the kernel does not guarantee that data supplied by a process is correct. An authorized caller can still send a malformed request. The provider must handle that data according to its protocol.

The distinction between kernel guarantees and service responsibilities is explained in [the kernel and userspace boundary](kernel-boundary.md). The disappearance of a provider and its consequences for clients are covered in [resilience](resilience.md).
