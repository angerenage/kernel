# Isolation, failures, and component replacement

Moving parts of the system into separate processes provides better failure isolation. A crashing driver should not automatically bring down the kernel or every other process with it.

**Isolation alone does not guarantee resilience.** If the driver's consumers stop working as soon as it disappears, the system has not necessarily gained the ability to recover.

## Detect and handle a disappearance

Components must be able to detect some failures, handle the loss of their resources, and rediscover the services they depend on when their design allows it.

Supervisors can restart some programs. The [registry](service-discovery.md) can then help consumers find a new instance of a service.

However, restarting the provider does not automatically restore its client relationships or state. Clients must rebuild what they need if they were designed to do so.

### Example of recovery after the VFS disappears

Consider a program reading a file when the VFS disappears. It can detect the failure because the capabilities it was using are unexpectedly revoked, so operations on them now fail.

A client prepared for this situation could look for a new VFS instance in the registry, reopen the file, restore its read position, and resume its work. This requires it to have kept enough information to rebuild its state and to accept the loss of the previous resources.

The VFS protocol does not necessarily need to change for this case. Recovery mainly depends on the consumer's behavior. This is a possible scenario, not a guarantee of automatic recovery.

## Replacement is not a universal guarantee

I do not want to impose the complexity of recovering from every possible failure on every program. Some incidents should remain exceptional. Designing full recovery into every consumer could cost more than it provides.

Replacing a provider with another that implements the same protocol is therefore **a possibility provided by the architecture**, not a guarantee for every service or application.

This possibility depends on the [communication interfaces](capability-model.md), [provider discovery](service-discovery.md), and the behavior of consumers.

## Recognize critical failures

Some failures cannot reasonably be recovered from with the current organization.

Services such as `init`, the registry, and the device manager are central enough that their disappearance may prevent the system from returning to a working state.

This does not necessarily mean stopping every process immediately. However, when there is no realistic way to restore essential components, it may be better to shut down cleanly than to continue indefinitely in a degraded state.

The boundary between a local and a critical failure still needs to be defined more precisely. For now, the goal is to preserve mechanisms that allow resilience to be built gradually without claiming that it is already guaranteed everywhere.
