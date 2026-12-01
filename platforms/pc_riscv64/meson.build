platform_limine_arch = 'riscv64'

platform_kernel_c_args += [
	'-DPLATFORM_PC_RISCV64',
	'-march=rv64imac',
	'-mabi=lp64',
]

platform_userspace_c_args += [
	'-march=rv64gcv',
	'-mabi=lp64d',
	'-mrvv-vector-bits=128',
]

platform_kernel_objects += [
	files('../paging_transaction.c'),
	files('../iommu_page_table.c'),
	clang_riscv64_elf.process(files('entry.asm')),
	clang_riscv64_elf.process(files('../../boot/limine/mp_entry_riscv64.asm')),
	clang_riscv64_elf.process(files('interrupts.asm')),
	clang_riscv64_elf.process(files('hal/userspace.asm')),
	clang_riscv64_elf.process(files('thread.asm')),
	files('hal/cache.c'),
	files('hal/cpu.c'),
	files('hal/acpi.c'),
	files('hal/device_tree.c'),
	files('hal/clock.c'),
	files('hal/hcf.c'),
	files('hal/interrupts/interrupts.c'),
	files('hal/interrupts/aplic.c'),
	files('hal/interrupts/imsic.c'),
	files('hal/interrupts/plic.c'),
	files('hal/iommu/iommu.c'),
	files('hal/iommu/rimt.c'),
	files('hal/iommu/riscv.c'),
	files('hal/paging.c'),
	files('hal/serial.c'),
	files('hal/syscall.c'),
	files('hal/userspace.c'),
]
