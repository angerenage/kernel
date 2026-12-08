# Resource directory and grants

## Aggregate object

`kernel/src/capability/kernel_resource.c` owns one kernel routing object in `kernel_resources_object_id`. `kernel_capability_resources_init()` creates it after every individual provider initializer. `kernel_capability_resources_grant()` gives init `CAP_CALL | CAP_READ | CAP_DELEGATE`.

The protocol in `include/base/kernel_resource.h` has two operations:

- `KERNEL_RESOURCES_OP_LIST` returns a page of available `kernel_resource_type` values
- `KERNEL_RESOURCES_OP_ACQUIRE` creates a grant for one selected provider in the calling process

Both operations require `CAP_READ` in addition to the `CAP_CALL` required by common call admission.

## Availability and ordering

`kernel_resources_available()` evaluates provider availability on every list call. The returned order is fixed by the implementation:

1. boot modules
2. serial
3. loader
4. framebuffer
5. DMA
6. interrupts
7. ACPI
8. Device Tree
9. x86 I/O ports

A resource ID is omitted when its provider reports unavailable. Module availability requires a nonempty initialized inventory and a published provider object. Firmware, DMA, and interrupt providers apply their subsystem-specific checks. I/O ports are compiled into this switch only for x86_64 or the dedicated test configuration.

Serial availability requires both its kernel capability object and an initialized HAL console. Framebuffer availability validates the retained boot descriptor, computed byte size, exclusive physical range, and published provider object. The list and acquire paths use the same predicates.

## List flow

`kernel_resources_list_handler()` validates the exact fixed request, converts the 64-bit offset and capacity to `size_t`, then builds the current ID array on its stack.

1. An offset beyond the current total produces an empty page.
2. The returned count is limited by the requested capacity.
3. Size multiplication and addition are checked.
4. The complete response must fit the caller's response capacity.
5. A temporary heap response is allocated, filled, copied to the call buffer, and freed.

The response reports both `total` and `returned`. A zero-capacity request is valid when the response buffer can hold the fixed header.

`kernel_resources_list()` in `userspace/system/kernel_resource.c` independently validates the response size, count, total, offset relationship, and caller-provided capacity before copying IDs out.

## Acquire flow

`kernel_resource_acquire_handler()` validates the resource ID and dispatches to the provider-specific grant function. The new grant always targets `req->caller`. The aggregate grant is therefore a factory authority, not a transferable handle to an already-created caller grant.

Examples of produced rights are:

| Resource | Root rights returned to the caller |
|---|---|
| modules provider | `CAP_CALL | CAP_READ | CAP_DELEGATE` |
| serial | `CAP_CALL | CAP_WRITE | CAP_DELEGATE | CAP_DELEGATE_PEER` |
| framebuffer | `CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DELEGATE` |
| x86 I/O ports | `CAP_CALL | CAP_READ | CAP_WRITE | CAP_MAP | CAP_DERIVE | CAP_DELEGATE` |

Other rights are defined by their provider chapters. The directory does not accept a requested rights mask and does not attenuate the provider's root grant.

If the provider is unavailable, acquire returns `SYSCALL_STATUS_UNAVAILABLE`. Grant creation failure returns `FAILED`. If writing the successful response fails, the handler destroys the newly created grant before returning the write error. The userspace acquire wrapper initializes its output to invalid and drops a returned grant when an otherwise successful response is malformed.

## Bootstrap handoff

`kernel_launch_init_process()` creates the aggregate grant after loading init but before spawning its main thread. The grant ID is embedded in `struct init_startup_info` beside the root memory allocator grant.

`userspace/programs/init/src/init_crt0.c` validates the ID and retains it in `struct init_state`. Init then acquires serial for its early output Stream, modules and the kernel loader for boot-program startup, the framebuffer for the terminal, and hardware roots for the device manager.

Ordinary child startup records do not contain the aggregate directory. Init delegates only the resources selected for that child.
