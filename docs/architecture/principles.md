# Architectural principles

This system is my attempt to build a **pragmatic microkernel**, a simple and efficient kernel that provides the mechanisms needed by a modern system without trying to follow an academic definition of a microkernel at all costs.

I draw inspiration from other operating systems, but my main goal is to adapt their ideas to my needs. I am not trying to build the smallest possible kernel or an architecture where every responsibility must be moved to userspace. I want a consistent foundation on which to build the rest of the system.

The *pragmatic* nature of this approach remains subjective. It does not mean that the current choices are universally better or final.

This does not make the architectural rules optional. I distinguish between design preferences, which may admit explicit and justified exceptions, and guarantees that other components must be able to rely on.

## Preserve freedom of implementation

I want to provide a common foundation without deciding more than necessary about what is built on top of it. Freedom of implementation does not mean the absence of a common model. Some rules are necessary for components to communicate, share resources, and remain isolated.

Beyond these rules, I prefer to leave decisions to the components that actually need to make them. A protocol defines what its participants can expect from each other, not how each participant must organize its implementation.

This does not mean preparing for every imaginable use or making every component replaceable at runtime. I would rather preserve the possibility of a different implementation through a clear contract than introduce a general abstraction for a need that does not yet exist.

## Containing complexity

An architecture cannot make the complexity of hardware or protocols disappear. A PCI driver, for example, will always have to handle the details of the bus and its devices. What the architecture can do is keep that complexity from spreading to every other component.

A component may be complex internally while exposing a relatively simple interface. Its consumers then need to know neither its algorithms nor its internal organization to use its services.

I pay particular attention to **dependencies**. Algorithmic complexity is often confined to one module, while a poor dependency can affect every component that shares it. The more places use it, the more expensive it becomes to remove.

This does not justify hiding every difference behind an abstraction. An interface that requires a large amount of extra code to hide very little can increase overall complexity instead of reducing it. When its implementation becomes disproportionate, the interface itself should also be questioned.

My goal is therefore to limit the complexity that each component imposes on others, rather than artificially reducing the complexity of each implementation.

## Limit fundamental mechanisms

Kernel simplicity cannot be measured only by its number of lines of code. It also depends on the number of fundamental concepts that need to be understood and on how their responsibilities are separated.

I prefer a small set of general mechanisms from which more specialized features can be built. [Capabilities](capability-model.md) and signals are central to this approach.

This does not mean that new primitives are forbidden. However, an additional primitive should provide something that existing interfaces cannot achieve cleanly, such as simplifying a fundamental mechanism, avoiding an unnecessary dependency, or meaningfully improving how it works.

If it only groups operations that are already available, it is often better to review the existing interfaces before adding a new one.

## Design interfaces that can last

The system's mechanisms depend on one another. The closer an interface is to their foundations, the more components are likely to be affected when it changes.

It is generally easier to replace a local implementation than to change a shared protocol, and easier to change a protocol than to modify a fundamental kernel primitive. I therefore try to build with existing contracts first, then evolve them when a concrete need justifies it.

This distinction also matters for performance. I do not necessarily aim for the fastest implementation in the first version, especially when the complexity cost is high and the benefit uncertain. However, I want **the interface to leave room for implementation optimizations** without requiring changes to every consumer.

There is no reason to postpone a simple and useful optimization. The goal is not to deliberately produce a poor implementation, but to avoid locking complexity into fundamental contracts too early.

Rules for the implementation itself are covered in the [compilation and abstraction principles](../development/compilation-and-abstractions.md).

## Build through composition

Moving part of the logic into userspace processes helps separate responsibilities and isolate some failures. However, a mechanism may still belong in the kernel even if it could be implemented in userspace. The criteria and exceptions are described in [the boundary between the kernel and userspace](kernel-boundary.md).

Above all, I want it to be possible to add a driver, file system, or service without constantly modifying existing components. This relies on shared contracts, capabilities, and [service discovery](service-discovery.md) mechanisms.

The project is still experimental, and its mechanisms will evolve. I am still its main developer and sole maintainer. This does not make my choices beyond question, but it encourages me to preserve a degree of architectural consistency. In particular, I want to retain the ability to add new components through composition rather than through an accumulation of dependencies.

This alone does not guarantee performance, security, or recoverability. These properties will need to be measured, tested, and improved as development continues. The documentation should explain not only how the system works, but also the reasons behind its contracts and tradeoffs.
