#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <base/dma.h>

struct address_space;
struct mapping;
struct dma_binding;

/* Diagnostic retained for the most recently reported fault on a controller. */
struct dma_fault_info {
	dma_source_t source;
	uint64_t address;
	uint64_t reason;
	uint64_t flags;
	uint64_t sequence;
};

/* Reserved controller index used by identity-mapped DMA sources. */
#define DMA_DIRECT_CONTROLLER_INDEX UINT32_MAX

/* Discover the available IOMMU controllers for DMA. */
bool dma_init(void);

/* Shut down unused IOMMU controllers and release the DMA registry. */
bool dma_shutdown(void);

/* Return whether DMA source management is available. */
bool dma_available(void);

/* Return whether an index represents the identity-mapped DMA backend. */
bool dma_controller_is_direct(uint32_t controller_index);

/* Resolve a physical controller register address and local source ID into an opaque DMA source. */
bool dma_source_resolve(uint64_t controller_register_address, uint32_t local_source_id, dma_source_t* out_source);

/* Resolve one PCI requester through firmware IOMMU routing or direct DMA. */
bool dma_pci_source_resolve(uint16_t segment, uint16_t requester_id, dma_source_t* out_source);

/* Validate that a DMA source names an input implemented by an initialized controller. */
bool dma_source_valid(dma_source_t source);

/* Create a device AddressSpace compatible with one DMA source. */
bool dma_address_space_create(dma_source_t compatibility_source, struct address_space** out_space);

/* Synchronize one aligned subrange of an active DEVICE Mapping. */
bool dma_mapping_sync(struct address_space* device_space, struct mapping* mapping, size_t offset, size_t size,
		enum dma_sync_target target);

/* Attach a DMA source to a device AddressSpace. */
bool dma_bind(dma_source_t source, struct address_space* device_space, struct dma_binding** out_binding);

/* Declare that the attached source can no longer issue DMA. */
bool dma_binding_quiesce(struct dma_binding* binding);

/* Detach a DMA source from its device AddressSpace. */
bool dma_unbind(struct dma_binding* binding);

/* Recover an active binding for a DMA source. */
bool dma_binding_recover(dma_source_t source, struct dma_binding** out_binding);

/* Retain a DMA binding. */
bool dma_binding_retain(struct dma_binding* binding);

/* Release a DMA binding reference. */
void dma_binding_release(struct dma_binding* binding);

/* Return the source attached by a DMA binding. */
dma_source_t dma_binding_source(const struct dma_binding* binding);

/* Return a retained DEVICE AddressSpace while the DMA binding remains attached.
 * Release it with address_space_device_release(). */
struct address_space* dma_binding_address_space(struct dma_binding* binding);

/* Return whether a DMA binding remains attached. */
bool dma_binding_is_active(const struct dma_binding* binding);

/* Return whether an active DMA binding has been declared quiescent. */
bool dma_binding_is_quiesced(const struct dma_binding* binding);

/* Quarantine an attached source and retain its fault diagnostic. */
bool dma_fault_report(dma_source_t source, uint64_t address, uint64_t reason, uint64_t flags);

/* Consume pending hardware faults and quarantine their attached sources. */
void dma_fault_poll(void);

/* Return the most recently retained fault for one controller. */
bool dma_fault_query(uint32_t controller_index, struct dma_fault_info* out_fault);

/* Return whether a DMA binding was quarantined by a reported fault. */
bool dma_binding_is_faulted(const struct dma_binding* binding);
