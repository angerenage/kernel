# Boot modules

## Retained source records

The Limine boot layer normalizes modules into `struct boot_module` records in `include/boot/info.h`. Each record retains a borrowed module address, size, name, path, and media type for the kernel lifetime. Module IDs are their one-based indices in that fixed boot array. Zero is invalid.

`kernel/src/capability/boot_module.c` exposes two object classes:

- one provider object for enumeration and resolution
- one lazily created object per module for metadata, reads, and mappings

Provider initialization allocates the fixed inventory arrays and creates the provider routing object. The provider root is available only when that publication succeeded and `boot_module_count()` is nonzero. Per-module objects use the module ID as their kernel `object_id`.

## Enumeration and resolution

`MODULE_PROVIDER_OP_ENUMERATE` returns stable pages in boot order. The request supplies a 64-bit offset and count. The count is bounded by `CAP_MAX_RESPONSE_SIZE` and the admitted response capacity. Each entry contains ID, size, media type, and fixed-size name and path fields.

`MODULE_PROVIDER_OP_RESOLVE` accepts one NUL-terminated byte string. It scans modules in order and matches either the exact name or exact path. The first match receives a new module grant with `CAP_CALL | CAP_READ | CAP_MAP`. A missing name returns `BAD_ARGUMENT` in the current protocol.

The userspace helpers in `userspace/system/module.c` validate response sizes, IDs, NUL termination, counts, and pagination relationships.

## Module operations

`boot_module_handler()` resolves its one-based object ID back into the retained boot array for every call.

- `MODULE_OP_INFO` requires `CAP_READ` and returns the stable descriptor.
- `MODULE_OP_READ` requires `CAP_READ` and copies an exact bounded byte range into the capability response.
- `MODULE_OP_MAP` requires `CAP_MAP` and creates a read-only Mapping in the caller's address space.

A zero-size read succeeds when its offset is at or before the module end. Nonzero reads reject an overflow, a range outside the module, a size above `CAP_MAX_RESPONSE_SIZE`, or insufficient response capacity.

## Mapping flow

Module addresses come from the kernel direct map and need not be mapping-granule aligned. `boot_module_mapping_layout()` records the data offset within a mapping granule and rounds the covered size upward.

The first mapping of a module lazily creates one anonymous `struct memory`, copies the exact module bytes at that offset, and leaves the prefix and suffix zero filled. `boot_module_memories[module_index]` retains this isolated snapshot for later maps. Userspace therefore cannot observe adjacent bytes from the original boot pages.

Mapping then follows the ordinary address-space path.

1. Acquire the caller process and address space.
2. Retain or create the cached isolated Memory.
3. Create a read-only Mapping at an automatically selected address.
4. Publish a Mapping capability with call, read, map, destroy, and delegate rights.
5. Return the mapped address, mapping size, and module-data offset.

If Mapping publication fails, the handler unmaps and releases the unpublished Mapping. If response copying fails after publication, `kernel_mapping_discard_unpublished()` removes the caller grant and mapping.

The cached Memory and per-module routing objects remain for the kernel lifetime. Individual caller mappings follow normal process and Mapping teardown. Direct kernel resolution and bounded module reads continue to use the retained source descriptor, so the kernel loader does not need a second copy.

## Direct kernel use and bootfs

`kernel_capability_boot_module_get()` supports kernel code that receives a module capability. It uses `cap_object_acquire_for_use()`, checks the exact handler identity, resolves the module, then releases the routing-object reference. This path can require `CAP_READ` without requiring `CAP_CALL`.

Init gives the provider capability to bootfs. Bootfs enumerates module metadata, resolves a module when opening a file, and services filesystem reads with `module_read()`. The VFS sees only filesystem protocol objects and does not know that the files originate in boot memory.
