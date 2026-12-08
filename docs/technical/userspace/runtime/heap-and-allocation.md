# Heap allocation and growth

The heap has two layers. `userspace/runtime/heap.c` and `userspace/base/heap.c` obtain virtual memory for arenas. The shared allocator in `base/libc/heap.c` and `base/libc/stdlib/` divides those arenas into allocations.

## Initial configuration

`runtime_heap_init()` queries `process_self_info()` and `address_space_info()` to obtain the current process AddressSpace capability and its minimum mapping size. It accepts the startup heap only when:

- the base and size are nonzero
- the allocator capability is valid
- the AddressSpace reports `ADDRESS_SPACE_KIND_PROCESS`
- the mapping size is a nonzero power of two
- the startup base and size are aligned to that size
- the runtime has not already been configured

The self query returns grants for the process, its AddressSpace, and its main thread. Initialization drops the process and main-thread grants on every path. A valid configuration retains the AddressSpace grant and the startup allocator grant for later growth, installs the runtime globals, then calls `heap_init()`. If allocator initialization fails, growth mappings are rolled back, the retained AddressSpace grant is dropped, and every runtime global is reset so a later call can retry.

## Supplying arenas

`heap_grow_region()` in `userspace/base/heap.c` rounds each request up to `runtime_heap_granule`.

1. Acquire `userspace_heap_state_locked`.
2. If the unused suffix of the startup mapping is large enough, return its next consecutive range and advance `runtime_heap_used_size`.
3. Otherwise release the state lock and ask the startup allocator capability for a new Memory object.
4. Map that Memory read-write into the process AddressSpace with automatic placement.
5. Drop the Memory grant after the Mapping owns the relationship.
6. Store the Mapping grant and list link in fields that remain unused in the arena's permanently allocated prologue sentinel.
7. Return the complete mapped range as a new allocator arena.

On mapping or Memory-drop failure, the hook unmaps a created Mapping and drops the Memory grant. Successful growth mappings remain in a private list, which preserves the Mapping IDs needed for failure rollback and future contraction work. The active heap does not currently contract or return arenas to the allocator.

Multiple threads can exhaust the startup interval concurrently without overlap because its cursor is protected by `userspace_heap_state_locked`. Later allocation and mapping calls happen outside that lock. They may proceed concurrently and rely on the memory and AddressSpace providers for their own synchronization.

## Allocator organization

`heap_init()` resets a single global free list, obtains the first arena, and then marks the allocator initialized. Each arena contains:

- an allocated prologue sentinel
- one or more ordinary blocks
- an allocated epilogue sentinel

Every block has a header and footer containing its aligned size and used bit. Free blocks also use header fields for an address-ordered doubly linked free list. Sentinels prevent `coalesce_block()` from crossing arena boundaries.

`malloc()` rounds the payload to `HEAP_ALIGN`, which is 16 bytes, and uses the first sufficiently large free block. It splits only when the remainder can hold `heap_min_block_size`. If no block fits, `grow_heap()` requests an arena of at least 16 KiB including sentinel space, rounds it to the platform mapping granule, then retries.

`free()` marks the block free, merges free physical neighbors within its arena, and reinserts the result by address. `realloc()` returns the same allocation when it is already large enough. Growth always allocates a new block, copies the old payload capacity, then frees the old block. It does not grow into an adjacent free block. `calloc()` checks multiplication overflow before allocation.

## Synchronization and invalid inputs

Allocator metadata mutation and free-list traversal use `userspace_heap_locked`, a process-local spin lock. `malloc()` releases it before requesting another arena, then reacquires it when attaching that arena. This prevents a blocking capability call from holding the allocator lock. `realloc()` reads the selected block's size and used bit before calling `malloc()`, so callers must not free or resize the same allocation concurrently.

The allocator assumes pointers passed to `free()` and `realloc()` came from the same live heap. `free()` ignores a pointer whose computed header is already marked free, but it does not validate arena membership, alignment, block size, or footer consistency. Invalid pointers and metadata corruption can access arbitrary memory. This is ordinary allocator precondition behavior, not a memory-safety guarantee.

## Tests and limits

`test/heap/` covers alignment, reuse, splitting and coalescing, multiple arenas, allocation failure, `calloc`, `realloc`, strings, and concurrent allocation. Its `heap_grow_region()` supplies bytes from a test array.

`test/runtime_heap_test.c` exercises runtime initialization with mocked process, Memory, and AddressSpace operations. It covers self-query grant cleanup, state rollback and retry after allocator failure, Mapping grant tracking, and rollback of tracked growth. Process teardown and contraction of a live heap are not covered.

The allocator has no per-thread cache, guard pages, quarantine, corruption detection, or heap contraction. Allocation time is linear in the free-list length.

AddressSpace and Mapping ownership are described in [address spaces and mappings](../../core/memory/address-spaces-and-mappings.md).
