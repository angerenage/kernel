# Boot implementation

The boot component converts the selected bootloader protocol into a small kernel-facing interface. Limine is the only implemented backend. It supplies immutable boot facts through `struct boot_info` and active CPU startup through the functions in `include/boot/protocol.h`.

## Implementation map

- [Limine handoff](limine.md) describes requests, response validation, normalized records, borrowed bootloader storage, and publication.
- [Image construction and command line](image-and-command-line.md) describes the generated Limine image, module list, root filesystem, build options, and command-line parsing.
- [CPU discovery and startup](cpu-startup.md) follows bootstrap entry, topology construction, application-processor launch, synchronization, and architecture differences.
- [Kernel initialization](../kernel/initialization.md) starts where the bootstrap CPU calls `kernel_main()`.
- [Initial userspace launch](../kernel/userspace-launch.md) covers module lookup, ELF loading, initial grants, and the first userspace thread.

The boot component does not initialize allocators, adopt module memory, or start userspace. Those operations belong to later kernel stages.

## Ownership boundary

`boot/limine/boot.c` copies memory-range records and module descriptors into fixed static arrays. Pointers inside module descriptors, the command line, firmware roots, framebuffer address, and Limine CPU records still refer to storage supplied by Limine. The current kernel never makes bootloader-reclaimable ranges available to the PMM, so that storage is not reclaimed during normal boot.

This is current lifetime behavior, not a backend-independent ownership guarantee. A backend that reclaims boot memory would need to copy or otherwise retain every borrowed object before publication.

## Fixed limits

The Limine backend accepts at most 64 CPUs, 256 memory-map entries, and 64 modules. These are private constants in `boot/limine/boot.c`. Exceeding the memory-map or module limit makes `boot_init()` fail. CPU count is checked when topology is requested.

Native coverage is concentrated in `test/boot/state.c`, `test/boot/topology.c`, and `test/boot/cmdline.c`. The real firmware-to-entry transition and Limine AP trampoline are exercised only by booting the generated image.
