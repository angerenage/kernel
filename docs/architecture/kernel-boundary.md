# The boundary between the kernel and userspace

I prefer to place in userspace anything that can be built there cleanly from kernel mechanisms. However, I am not trying to move every feature out of the kernel. Some responsibilities are simpler or more consistent when they remain close to fundamental mechanisms.

There is no automatic rule for making this decision. I consider the required guarantees, authority over resources, the dependencies introduced, and the actual complexity of both approaches.

## Decide where mechanisms belong

A mechanism that can technically be implemented in userspace may require additional interfaces, more communication, or an artificial separation of closely related components.

This boundary depends on hardware needs and constraints specific to each mechanism. The following two examples reflect current choices, but their placement remains open to change.

### DMA and the IOMMU

DMA and IOMMU management are currently integrated into the kernel. They are closely tied to memory, paging, and hardware isolation. This choice avoids building a system parallel to the existing memory mechanisms. It also keeps responsibility for security in the kernel instead of passing critical responsibilities to a userspace service.

However, this choice is not final. Some controllers or hardware configurations may require management by a userspace driver. In that case, keeping part of the mechanism in the kernel and another part in userspace could make the whole system needlessly complex. I am therefore open to moving more of these responsibilities to userspace when concrete constraints justify it.

### AML interpretation

The interpretation of AML, which is used by ACPI, shows why the boundary cannot be decided based only on a component's complexity.

AML is a complex mechanism that can access sensitive resources. Some information obtained through its interpretation may also be needed for kernel operations, such as powering off the machine.

One solution is to interpret AML in a userspace service and have it send the required information to the kernel. However, this creates a dependency on information produced by that service. Another option would be to integrate an interpreter limited to the kernel's needs.

Even a minimal interpreter would introduce significant complexity. It would not necessarily be able to handle every AML operation either, since some depend on resources managed in userspace, particularly PCI configuration spaces.

For now, AML interpretation remains in userspace. I prefer to revisit this decision when concrete needs justify the cost of another approach.

## The kernel as a source of authority

The kernel controls fundamental mechanisms and access rights to sensitive resources, including the CPU, memory, interrupts, and DMA.

Within the guarantees it provides, components can trust information that the kernel establishes or validates. For example, when a service receives a request on a capability, the caller's identity, the associated rights, and the call identifier are controlled by the kernel. The caller cannot simply forge them.

**This does not make the request data trustworthy.** An authorized process can send incorrect or malicious values. The kernel guarantees authority and exchange mechanisms, not the contents of userspace protocols. This division is explained in the [capability model](capability-model.md).

I also try not to expose more information than necessary. This is not protection based on keeping addresses or hardware details secret. Knowing such information should not be enough to compromise the system.

Still, limiting unnecessary information reduces the exposed surface and coupling to implementation details. ACPI and Device Tree structures can therefore be validated by the kernel before programs receive a more limited representation.

## A one-way dependency

I impose an architectural constraint. **The kernel must not need to request a service from userspace.**

Programs can request operations and resources from the kernel. The kernel, however, must not become a client of the services it is supposed to run.

Writing logs to a file is one example. If the kernel contacted a userspace file system itself, it would then depend on the VFS, storage drivers, and their protocols. I prefer a program to request logs from the kernel and then write them itself.

This rule does not prevent the kernel from sending signals or notifications, or from waking processes. It prevents the kernel's own operation from depending on a userspace service.

The concrete division of these responsibilities between `core`, `kernel`, and the other components is described in the [code layers](layers.md).
