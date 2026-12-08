# Device discovery and address translation

`firmware/dt/device.c` layers device-oriented queries on the validated token stream. Declarations are in `include/firmware/dt/device.h`. The helpers still return borrowed nodes and values. They do not create kernel device objects or reserve hardware resources.

## Compatible discovery

`dt_device_count()` and `dt_device_at()` walk the tree in depth-first order and require both an enabled node and a matching `compatible` string. They check the node's own `status` but do not prune descendants of disabled ancestors. The returned index follows blob traversal order.

`dt_node_with_string_at()` searches an arbitrary string-list property. Unlike device discovery, it does not filter disabled nodes. Callers that use it for hardware discovery must perform their own status check.

`dt_stdout_node()` resolves `/chosen/stdout-path`, falling back to `linux,stdout-path`. It strips serial options after `:`, resolves names through `/aliases`, and returns the selected borrowed node. The caller remains responsible for checking node status and device compatibility.

## Register tuples

`dt_node_reg_raw()` obtains `#address-cells` and `#size-cells` from the parent. Missing values default to two address cells and one size cell. Address widths must be one or two. Size widths may also be zero. Values above two are rejected. The `reg` byte count must be an exact multiple of the resulting tuple width.

`dt_node_reg()` then translates the starting address through each ancestor bus. Every traversed bus must have a `ranges` property. An empty property is an identity mapping. A populated property must contain exact child-address, parent-address, and size tuples with supported cell widths.

Exactly one half-open range must contain the complete register interval. Missing and overlapping matches fail, as do source interval, translated interval, and range-end overflows. A nonzero size cannot cross the selected window at any bus level. Three-cell PCI address formats are not supported by this generic path.

## PCI IOMMU routing

`dt_pci_iommu_route()` scans enabled PCI host nodes with `device_type = "pci"`. It applies the optional `iommu-map-mask`, then searches `iommu-map` entries for the requester identifier and optional PCI domain, which defaults to zero.

The selected controller phandle must be unique and identify an enabled node. The controller must declare `#iommu-cells = <1>`, and the map entry must contain one source cell and a nonzero length. The controller's first translated register interval supplies the hardware controller identifier. Multiple matching hosts or routes are rejected. A missing PCI domain defaults to zero. A malformed domain property is also ignored and leaves that default in place.

The route in `test/dt_test.c` maps masked requester `0x120` through an entry beginning at `0x100` with source base `0x200`. `dt_pci_iommu_route()` returns controller address `0x100000` and source `0x220`. Requester `0x200`, a route to a disabled controller, and PCI segment 1 do not match that fixture. Register tests also cover an interval ending at a translation-window boundary and rejection when one additional byte crosses it.

On AArch64, `hal_iommu_pci_source()` compares a DT route with an ACPI IORT route and rejects conflicting answers. RISC-V can discover controllers from RIMT or DT.

## PCI discovery boundary

General PCI host and segment discovery is performed by userspace firmware parsers. ACPI uses MCFG. Device Tree uses the public node view. The kernel firmware layer does not construct a common PCI topology.

See [HAL IOMMU discovery](../hal/iommu/discovery-and-routing.md) for controller attachment and [Capability views](capabilities.md) for the filtered Device Tree made available to userspace.
