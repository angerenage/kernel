# TLB synchronization

Page-table mutation and invalidation run while the global backend `paging_lock` is held. The lock serializes requests and protects hierarchy lifetime. It does not itself make remote CPUs discard translations. Each architecture supplies a different completion mechanism.

## x86_64

`x86_tlb_shootdown_range()` targets only CPUs recorded in a process space's `active_cpus` bitmap. Kernel-space changes treat every online CPU as active because upper kernel tables are shared. The implementation supports at most 64 CPU indices.

The current CPU executes `invlpg` once per 4 KiB page. A process range of at least 32 pages instead reloads CR3, which flushes nonglobal translations. Kernel ranges never use the CR3 shortcut because global translations could survive it.

Remote completion uses one global `x86_tlb_request`, per-CPU generation acknowledgements, and `x86_tlb_shootdown_lock`:

1. The sender filters the active bitmap to online CPUs.
2. It publishes the range, full-flush choice, target bitmap, and new generation.
3. It sends a synchronous LAPIC NMI to each target.
4. `x86_64_paging_handle_tlb_nmi()` performs the local flush and stores the generation in `x86_tlb_ack`.
5. The sender waits within a finite guest-progress budget until every target acknowledges.

The NMI path is connected in `platforms/pc_x86_64/hal/interrupts/interrupts.c`. A missing APIC facility, send failure, or exhausted acknowledgement budget calls `hcf()`.

## AArch64

`aarch64_tlb_shootdown_range()` executes `DSB ISHST`, one `TLBI VAAE1IS` per 4 KiB address, then `DSB ISH` and `ISB`. VAAE1 invalidates all ASIDs in the inner-shareable domain, so no software CPU bitmap or acknowledgement record is needed.

Valid-to-valid descriptor replacement uses `aarch64_replace_descriptor()` and architectural break-before-make:

1. Store an invalid descriptor.
2. Execute a complete `VMALLE1IS` invalidation with barriers.
3. Store the replacement.
4. Execute store and instruction barriers.

Protect and remap can therefore perform complete invalidations for individual leaf replacements before their final range invalidation. Successful unmap uses a complete invalidation. The code has no recoverable error result for TLBI execution.

## RISC-V

`riscv_tlb_shootdown()` first fences locally. A hierarchy change uses `sfence.vma x0, x0`. A leaf-only change fences each 4 KiB address in the request, even when the native leaf is larger.

After `fence rw, rw`, the sender invokes SBI RFENCE `REMOTE_SFENCE_VMA` once for each other online hart. It passes a one-bit hart mask with the target architecture ID as the mask base. SBI RFENCE is synchronous, so successful return is the remote completion acknowledgement. Missing CPU topology or any SBI error calls `hcf()`.

The implementation targets every online CPU for every space. It does not track active `satp` roots or use distinct ASIDs to narrow invalidation.

## LoongArch

`loongarch_tlb_shootdown()` always performs a complete invalidation on the current CPU with `invtlb 0x0`, then sends the dedicated TLB IPI to every other online CPU. Page-table stores are ordered with `dbar 0` and `ibar 0`.

The global request contains a source index and generation. `loongarch64_paging_handle_tlb_ipi()` performs the barriers and complete local invalidation, then publishes its generation acknowledgement. The sender waits within the same finite guest-progress budget used by x86_64. IPI send failure, invalid topology, more than 64 CPUs, or budget exhaustion calls `hcf()`.

The handler is connected through `platforms/pc_loongarch64/hal/interrupts/interrupts.c` and `interrupts/ipi.c`. Every mutation, including a successful map, broadcasts a complete flush to all online CPUs.

## Lifetime invariant

A table recorded for retirement remains allocated until the first synchronization completes. On failure, a newly allocated table remains allocated until rollback restores parent slots and the second synchronization completes. Only then may commit or abort return pages to the PMM.

This ordering prevents a CPU or hardware walker from following a stale table pointer after the page has been reused. It does not protect destruction of an active paging space, which performs no shootdown. See [paging spaces and activation](spaces-and-activation.md).

## Failure behavior

Shootdown APIs do not return status. x86_64 and LoongArch stop after a bounded acknowledgement failure. RISC-V treats firmware RFENCE failure as fatal. AArch64 relies on architectural broadcast completion. None of the backends can safely continue a caller-visible operation after cross-CPU synchronization fails because a target may retain a stale translation or page-walk reference. `test/platform/paging_ack_test.c` covers completed, filtered, and exhausted acknowledgement sets.
