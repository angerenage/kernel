# Service and device discovery in userspace

The kernel provides the [capabilities and communication mechanisms](capability-model.md) programs need to communicate and exchange rights over resources. On this foundation, userspace decides how to organize components and services so that they can discover and connect to one another.

I want to be able to add a driver or service without modifying other components to make room for it. Each program should be able to focus on the resources it receives and the interfaces it provides, rather than the entire chain in which it participates.

Two services are central to this organization, the **device manager** and the **registry**.

## Two complementary directions

The *device manager* starts from a **resource** and finds the **program** that can handle it. The *registry* starts from a **program's** need and allows it to find a **resource** that provides the expected protocol.

These are two complementary ways to connect independent components through capabilities.

## Discover devices and start their drivers

A device can be declared with its properties, resources, and compatibility identifiers. The device manager searches a YAML catalog for a matching driver and then starts it.

The program receives a capability representing the device it manages. This gives it access to the attached resources. It can also declare new child devices and pass suitable capabilities to them.

Discovery can therefore become **recursive**. A driver discovers devices, the device manager finds their drivers, and those drivers may in turn discover new resources.

Each component knows which resources it expects and which ones it can produce. It does not need to know every driver or service before or after it in the chain.

The current construction protocol, catalog matching, resource grants, and driver lifecycle are documented in [device manager and driver supervision](../technical/userspace/device-manager/index.md).

## Publish and find services in the registry

The registry allows a program to advertise a capability under a service identity, along with the name and version of the protocol it implements.

A consumer can search for a compatible service, obtain the corresponding capability, and communicate with its provider without knowing the provider's process identity in advance. The registry associates major and minor versions with advertisements. The evolution rules for these contracts, including the experimental status of `beta` protocols, are described in [interface evolution](../development/interface-evolution.md).

The registry also allows programs to **subscribe to protocol changes**. A program can set up a watch and receive a signal when a compatible advertisement appears, disappears, or changes. It can then search the available services again. This allows it to wait for a provider without depending on component startup order or immediate availability.

The current naming, version matching, capability transfer, and watch implementation is documented in the [userspace service registry](../technical/userspace/registry/index.md) chapter.

The consequences of a provider disappearing and the recovery options available to its consumers are covered separately in [component resilience](resilience.md).

Discovering a service remains separate from using its protocol. A file system can advertise a common interface without its consumers knowing its implementation or the hardware devices it uses.

The registry is useful when a program needs to find a provider, but it does not have to be involved in every relationship between components. A program can also receive a capability through explicit delegation and call the provider directly. The same communication and authority rules apply in both cases.

## Composition examples

The following two examples show how device manager capabilities and registry services work together without requiring every component to know the full chain.

### From a storage device to a file system

A bus or controller driver discovers a storage device and declares it to the device manager with a resource that provides access to its transport. The device manager can then start the matching storage driver, which uses the transport to expose a block device.

The partition driver can inspect the device and declare partitions as child devices. The device manager associates them with drivers that can interpret their file systems.

A file system driver can then publish a service capability in the registry. A component such as `init` can find this service and pass the resources needed to mount it to the VFS.

The chain starts with a hardware device but ends with a file protocol that other programs can use independently of the underlying hardware.

### From a USB controller to input or storage

A PCI driver discovers an xHCI controller and declares it to the device manager, which starts the corresponding driver. The xHCI driver enumerates connected USB devices, declares them as child devices, and attaches a USB transport capability to each one.

For a HID device, the device manager starts the matching HID driver. Using the transport capability, it interprets HID descriptors and reports, then advertises an input service in the registry. The input manager can discover this service and collect its events without knowing that they originate from USB.

For a USB storage device, a different driver acquires the same type of transport capability and uses it to expose a block device through the device manager. The partition driver can then discover this block device, identify its partitions, and declare them as child devices. File system drivers can subsequently handle these partitions.

Both paths use the same discovery mechanisms. The xHCI driver does not need to know which drivers will handle the devices it discovers, and higher-level consumers do not need to know which hardware controller provides their resources.
