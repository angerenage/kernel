# Cache maintenance

## Portable contract and callers

`include/hal/cache.h` separates two uses.

- `hal_cache_sync_for_device()` releases CPU cache ownership before DMA.
- `hal_cache_sync_for_cpu()` reacquires CPU ownership after DMA.
- `hal_cache_sync_executable_range()` makes written instructions visible on the current CPU.
- `hal_cache_sync_executable_range_all_cpus()` completes executable visibility on every online CPU.

`dma_mapping_sync()` validates complete normal-memory spans before calling the DMA operations. See [DMA cache synchronization](../../core/memory/dma-and-iommu.md).

`core/memory/address_space.c` calls the all-CPU executable operation before publishing executable mappings or adding execute permission. It passes direct-map addresses for materialized physical spans. Paging does not perform this maintenance itself.

DMA operations can return false for an invalid range or unsupported hardware facility. Executable synchronization has a void contract. Invalid ranges, invalid topology, reported delivery failures, and exhausted acknowledgement waits are treated as fatal.

## x86_64

The x86 backend treats DMA memory as hardware coherent. Both DMA directions validate null with nonzero size, then execute serializing `CPUID`. The address and size do not select cache lines.

Local executable synchronization also executes `CPUID`. Global synchronization holds `x86_cache_sync_lock`, serializes locally, publishes a generation, and sends a synchronization NMI to every other online CPU. Each NMI executes `CPUID` and release-publishes its acknowledgement.

The sender waits for every selected generation before returning. NMI routing is shared with paging synchronization and distinguished by the armed internal request state.

## AArch64

DMA synchronization derives the data-cache line size from `CTR_EL0`, rounds the range to line boundaries, and rejects null, overflow, or a non-power-of-two line size.

For device ownership it applies `DC CIVAC` to each line. For CPU ownership it applies `DC IVAC`. Both paths place `DSB SY` before and after the loop.

Local executable synchronization validates the complete half-open range before deriving its cache-line counts. Null nonempty ranges, address overflow, and invalid line sizes are fatal. It cleans data lines with `DC CVAU`, executes `DSB ISH`, invalidates instruction lines with `IC IVAU`, then executes `DSB ISH` and `ISB`.

Global synchronization performs that local inner-shareable sequence, publishes a generation, and kicks every other online CPU. Targets acknowledge after an `ISB` in `aarch64_cache_poll_sync()`. Interrupt handlers and lock polling call that function so a target can acknowledge while ordinary scheduling is unavailable.

## RISC-V

DMA synchronization requires Zicbom on every enabled Device Tree CPU and one consistent nonzero power-of-two `riscv,cbom-block-size`. Discovery accepts either `riscv,isa-extensions` or a `zicbom` token in `riscv,isa`. The first probe publishes an atomic available or unavailable state.

The backend rounds to cache-block boundaries. Device ownership uses `CBO.FLUSH`, CPU ownership uses `CBO.INVAL`, and both are surrounded by `fence iorw, iorw`.

Local executable synchronization is `FENCE.I`. The global path publishes prior writes, performs local `FENCE.I`, then invokes SBI RFENCE `REMOTE_FENCE_I` separately for every other online hart. SBI success is the completion acknowledgement.

## LoongArch

The LoongArch backend assumes platform DMA coherency. Both DMA directions validate the pointer for a nonzero size and execute `DBAR 0` for ownership ordering.

Local executable synchronization executes `DBAR 0` followed by `IBAR 0`. The global path publishes a generation and sends the dedicated cache IPI to each other online CPU. The IPI performs the local barrier pair and acknowledges the generation before the sender returns.

## Concurrency and tests

x86_64, AArch64, and LoongArch serialize global executable synchronization with one interrupt-saving lock and one generation record. Their fixed acknowledgement arrays support at most 64 CPU indices. Each wait uses the same finite relaxation limit as TLB shootdowns and treats exhaustion as fatal. RISC-V relies on synchronous SBI calls rather than a shared acknowledgement array.

`test/address_space/architecture.c` verifies that core synchronizes only present backing and handles executable prefault ranges. `test/mocks/hal/cache.c` records those calls. `test/platform/cache_range_test.c` covers cache-line alignment, top-of-address-space handling, overflow rejection, and invalid line sizes. `kernel/test/selftests/cpu.c` exercises all-CPU executable synchronization against online, waiting, and busy CPUs on real architecture backends.

There are no native instruction-cache coherency tests that execute newly written code, and DMA cache instruction behavior is not executed by hosted tests.
