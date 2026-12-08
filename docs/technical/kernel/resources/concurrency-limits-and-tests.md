# Resource concurrency, limits, and tests

## Static and retained state

The aggregate directory, serial object, framebuffer object, and module-provider object are static kernel-lifetime roots. They have no shutdown path. Their grants still follow ordinary process cleanup and capability topology rules.

Boot-module metadata and framebuffer descriptors borrow boot-retained storage. Module mappings use cached isolated snapshots, while the framebuffer uses one cached physical Memory after ownership validation. These objects are not released after the last caller mapping.

I/O-port child resources differ. Their observed routing objects destroy themselves after the last grant and free the heap descriptor after active uses drain.

## Synchronization boundaries

Kernel capability handlers execute synchronously with a retained routing object and an admitted rights snapshot.

- `boot_module_state_lock` protects first inventory publication, per-module routing IDs, and isolated backing slots. Allocation and byte copying occur outside the lock, then competing candidates converge on the published state.
- `framebuffer_memory_lock` protects the framebuffer backing singleton.
- each serial backend uses one bounded atomic lock for normal initialization, mapping, and byte-range output
- capability grant observers run from retained change records after the topology lock is released
- each process lock protects its I/O-port mapping list, bitmap, and generation
- the x86 HAL serializes cross-CPU I/O permission invalidation

Module enumeration and resource-directory enumeration allocate response storage per call. They do not hold provider locks while copying the response.

## Rollback patterns

Factory handlers destroy newly created grants when a successful internal operation cannot be returned to the caller. Module and framebuffer map handlers also discard the newly published Mapping and unmap it from the caller. Userspace wrappers for directory acquisition, module resolution and mapping, framebuffer mapping, and I/O-port derivation drop a valid returned grant before rejecting malformed success data.

Allocation failure before publication returns `FAILED` without installing caller-visible state. I/O-port state allocation occurs outside the process lock, then publishes only if another thread has not already installed a state object.

The provider objects do not revoke successful results merely because their original factory grant is later dropped. Derivation topology controls only objects explicitly created as children, such as I/O-port ranges.

## Current limits

- The resource directory contains a compiled enum and switch rather than dynamic provider registration.
- Only init receives the directory root during production boot.
- Boot modules and the framebuffer are immutable boot inventory. There is no hot removal or replacement.
- Module lookup is a linear exact-name or exact-path scan.
- Module and framebuffer mappings use the kernel's minimum mapping granule. Module padding is zero filled, while framebuffer padding must remain inside exclusive framebuffer memory.
- Serial is write-only and unbuffered at the kernel capability layer. Normal output has finite lock and transmitter polling budgets, while emergency output remains a separate takeover path.
- I/O-port resources, TSS bitmaps, and port instructions exist only on x86_64.
- Port mappings authorize complete capability ranges. There is no partial unmap operation.

Filesystem implementations are not part of this layer. Bootfs is one replaceable consumer of boot-module capabilities. FAT32 and other filesystem providers remain behind the userspace filesystem protocol.

## Tests

The `kernel_capability` native test executable includes:

- `test/kernel_capability/kernel_resource.c` for provider-backed availability, pagination, rights, caller targeting, acquisition, and response rollback
- `test/kernel_capability/module.c` for resolution, enumeration, direct use, reads, isolated mapping padding, concurrent publication, shared backing, and rollback
- `test/kernel_capability/boot_resource.c` for framebuffer metadata, physical ownership, memory type, mapping rights, repeated maps, and response rollback
- `test/kernel_capability/serial.c` for separation of call and write authority, console availability, and write failure propagation
- `test/kernel_capability/io_port.c` on x86_64 for range derivation, width checks, direct operations, mapping, rights removal, and bitmap contents

`test/io_port/state.c`, registered as `io_port` on x86_64, covers process-state allocation, overlapping mappings, generation caching, removal, invalidation, and process teardown.

Boot handoff coverage in `test/boot/state.c` validates retained modules and framebuffer records. There are no native tests that execute real serial hardware or the architecture TSS invalidation path. The x86 kernel selftests cover local bitmap loading and cross-CPU invalidation integration.
