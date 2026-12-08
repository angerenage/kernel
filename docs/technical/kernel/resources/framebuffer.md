# Framebuffer resource

## Availability and metadata

`kernel/src/capability/boot_resource.c` creates one framebuffer routing object with provider object ID `KERNEL_RESOURCE_TYPE_FRAMEBUFFER`. The retained descriptor comes from `boot_framebuffer_get()`.

`framebuffer_get()` rejects an absent descriptor, zero byte size, values that do not fit `size_t`, and overflow in `pitch * height`. Availability also requires successful routing-object publication and a complete rounded physical interval contained in a `MEM_RANGE_FRAMEBUFFER` entry without an overlapping entry of another type. It does not interpret the pixel format beyond returning the boot protocol fields.

`FRAMEBUFFER_OP_INFO` requires `CAP_READ` and returns:

- total byte size
- width, height, pitch, and bits per pixel
- memory model
- red, green, and blue mask sizes and shifts

The userspace wrapper in `userspace/system/framebuffer.c` verifies nonzero geometry, recomputes the byte size, and rejects a malformed response.

## Writable mapping

`FRAMEBUFFER_OP_MAP` requires `CAP_READ | CAP_WRITE | CAP_MAP`. The mapping path shares `external_mapping_create()` with the provider's retained framebuffer state.

1. Convert the direct-map framebuffer address to a page-aligned physical interval.
2. Verify that every exposed page belongs exclusively to the framebuffer memory-map range.
3. Query the kernel mapping for its memory type when possible.
4. Use that type when the HAL supports it, otherwise reject an unsupported queried type.
5. Lazily create and retain one external physical Memory for the interval.
6. Map it read-write into the caller's address space.
7. Publish a Mapping capability and return its address, size, and framebuffer offset.

If the kernel mapping cannot be queried, the provider uses `MEMORY_TYPE_NORMAL`. A successful query preserves types such as write combining.

`framebuffer_memory_lock` protects the singleton cached Memory. Repeated map calls share that backing while creating independent Mapping objects in caller address spaces.

## Rights and lifetime

The root framebuffer grant has call, read, write, map, and delegate rights. It does not include destroy because the boot framebuffer is not owned by a caller.

The returned Mapping capability includes call, read, write, map, destroy, and delegate rights. Mapping access is read-write and cannot be made executable through this operation.

Failure before publication releases the caller process, Memory retain, and Mapping. Response-copy failure calls `kernel_mapping_discard_unpublished()`. Successful mappings remain ordinary process-owned Mappings and can outlive the framebuffer provider grant.

Init acquires the framebuffer only when available and delegates it to the terminal process. The terminal validates the format again, maps it, drops the framebuffer grant, and retains the Mapping until cleanup. Terminal rendering is documented in [framebuffer terminal and rendering](../../userspace/input-and-terminal/terminal-rendering.md).
