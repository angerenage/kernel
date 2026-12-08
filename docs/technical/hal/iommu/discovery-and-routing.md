# Discovery and source routing

## Descriptors and stable order

`hal_iommu_controller_count()` and `hal_iommu_controller_at()` enumerate `struct hal_iommu_controller_descriptor`. A descriptor is firmware-derived and immutable. It identifies the hardware kind and register address, plus architecture-specific fields needed before MMIO access.

`dma_init()` in `core/dma.c` copies descriptors in platform order. It rejects a zero register address and any duplicate register address. Physical controllers remain uninitialized until `dma_source_valid()` or device-space creation calls `dma_controller_initialize()`.

Kernel boot calls `dma_init()` after PMM, address-space, and heap initialization. Descriptor validation failure stops boot. A platform with no discovered controller is valid and still receives the direct-DMA pseudo-controller. That synthetic controller has an explicit Direct DMA kind and cannot be confused with a physical VT-d controller.

A `dma_source_t` combines the core controller index in its high 32 bits with the controller-local source ID in its low 32 bits. The token is an identity, not authority. The kernel capability provider owns exclusive source claims.

## PCI routing flow

`dma_pci_source_resolve()` asks every descriptor whether it owns a PCI segment and requester ID:

1. Each `hal_iommu_pci_source()` distinguishes no route, a match, a route owned by another descriptor, and a routing failure.
2. Exactly one match produces a translated source token.
3. More than one match rejects the request as ambiguous.
4. A firmware route with no discovered matching controller rejects the request.
5. A conflict or unsupported route rejects the request.
6. Only the absence of any firmware route produces a source on `DMA_DIRECT_CONTROLLER_INDEX`.

`dma_source_resolve()` is a separate explicit path. It matches a controller register address and accepts the caller-provided local ID. Validation checks the controller's reported source width and any finite source count carried by the descriptor. It does not otherwise prove that firmware routes the ID through the controller.

## Architecture discovery

x86_64 reads the first ACPI DMAR and IVRS tables in `platforms/pc_x86_64/hal/iommu/iommu.c`. DMAR DRHD structures become Intel VT-d descriptors and retain their device-scope byte ranges. IVRS IVHD types `0x10`, `0x11`, and `0x40` become AMD descriptors, with duplicate register addresses suppressed inside IVRS parsing.

AArch64 enumerates every `arm,smmu-v3` Device Tree node with a valid first register and every SMMUv3 IORT node. `hal_iommu_pci_source()` compares `dt_pci_iommu_route()` with `aarch64_iort_pci_route()`. Conflicting controller addresses or StreamIDs report a routing failure. IORT translation follows mappings from the matching PCI root complex until it reaches an SMMUv3 node.

RISC-V enumerates `riscv,iommu` Device Tree nodes and type-0 RIMT nodes whose flag bit 0 is clear. PCI routing parses revision 1 root complex mappings, translates requester ranges to device IDs, and follows destination offsets to platform IOMMU nodes. Device Tree and RIMT routes must agree when both describe a requester.

LoongArch parses revision 1 ACPI IOVT controller structures whose flag bit 0 is clear. It retains segment, address widths, page-table levels, leaf mask, register size, device ID, and maximum device count. PCI routing treats every requester below `maximum_device_count` in the descriptor's segment as owned by that controller. The same count is a descriptor bound for explicit source resolution and later attachment validation.

## Ownership limits

- x86 routes PCI requesters through include-all VT-d units and one-hop endpoint scopes. Scope paths that require PCI bridge traversal and sub-hierarchy scopes report a routing failure instead of direct DMA. AMD routing treats an IVHD as owning all requester IDs in its segment and does not parse per-device IVRS entries.
- Device Tree and ACPI descriptions are appended rather than deduplicated on AArch64 and RISC-V. If both enumerate the same register address, `dma_init()` rejects all DMA initialization.
- LoongArch records `device_id` and most firmware flags but does not use them for requester selection. Multiple controllers covering the same segment make PCI resolution ambiguous.
- No backend resolves non-PCI firmware requester paths through `hal_iommu_pci_source()`. Explicit register-address resolution remains available to privileged kernel capability callers.

Firmware consumption declarations are implemented by `x86_64_iommu_acpi_consumed_tables()`, `aarch64_iommu_acpi_consumed_tables()`, `aarch64_iommu_device_tree_consumed_nodes()`, `riscv64_iommu_acpi_consumed_tables()`, `riscv64_iommu_device_tree_consumed_nodes()`, and `loongarch64_iommu_acpi_consumed_tables()`.
