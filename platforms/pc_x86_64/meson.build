platform_limine_arch = 'x86_64'

platform_kernel_c_args += [
	'-DPLATFORM_PC_X86_64',
	'-mno-red-zone',
	'-mcmodel=kernel',
	'-mno-80387',
	'-mno-mmx',
	'-mno-sse',
	'-mno-sse2',
]

platform_userspace_c_args += [
	'-msse2',
	'-mfpmath=sse',
	'-mno-avx',
	'-mno-avx2',
	'-mno-avx512f',
]

platform_kernel_objects += [
	files('../paging_transaction.c'),
	files('../iommu_page_table.c'),
	clang_x86_64_elf.process(files('entry.asm')),
	clang_x86_64_elf.process(files('../../boot/limine/mp_entry_x86_64.asm')),
	clang_x86_64_elf.process(files('interrupts.asm')),
	clang_x86_64_elf.process(files('hal/syscall.asm')),
	clang_x86_64_elf.process(files('hal/userspace.asm')),
	clang_x86_64_elf.process(files('thread.asm')),
	files('hal/cache.c'),
	files('hal/cpu.c'),
	files('hal/acpi.c'),
	files('hal/device_tree.c'),
	files('hal/clock.c'),
	files('hal/hcf.c'),
	files('hal/io_port.c'),
	files('hal/interrupts/apic.c'),
	files('hal/interrupts/interrupts.c'),
	files('hal/interrupts/pic.c'),
	files('hal/iommu/iommu.c'),
	files('hal/iommu/routing.c'),
	files('hal/iommu/vtd.c'),
	files('hal/iommu/amd.c'),
	files('hal/paging.c'),
	files('hal/serial.c'),
	files('hal/syscall.c'),
	files('hal/userspace.c'),
]
