test_inc = include_directories('../include')
device_manager_test_inc = include_directories(
	'../userspace/include',
	'../userspace/programs/device_manager/include',
)
userspace_stdio_test_inc = include_directories(
	'../include/libc',
	'../userspace/include',
	'../userspace/programs/vfs/include',
)
runtime_heap_test_inc = include_directories('../userspace/include')
criterion = dependency('criterion', native: true, required: true)
threads = dependency('threads', native: true)

test_common_c_args = [
	'-std=gnu17',
	'--coverage',
	'-DCORE_LOCK_DEBUG=1',
	'-DBASE_FORMAT_FLOAT=1',
	'-DBASE_STDLIB_RENAME_ALLOC=1',
	'-DHAL_IOMMU_MOCK=1'
]
test_common_link_args = ['--coverage']
elf_loader_test_c_args = []
if platform == 'pc_x86_64'
	test_common_c_args += ['-DIO_PORT_TEST=1']
	elf_loader_test_c_args += ['-DPLATFORM_PC_X86_64']
elif platform == 'pc_aarch64'
	elf_loader_test_c_args += ['-DPLATFORM_PC_AARCH64']
elif platform == 'pc_riscv64'
	elf_loader_test_c_args += ['-DPLATFORM_PC_RISCV64']
elif platform == 'pc_loongarch64'
	elf_loader_test_c_args += ['-DPLATFORM_PC_LOONGARCH64']
endif


if test_sanitizers
	test_common_c_args += [
		'-fsanitize=address,undefined',
		'-fno-omit-frame-pointer',
		'-fno-sanitize-recover=all',
	]
	test_common_link_args += ['-fsanitize=address,undefined']
endif

test_environment = environment()
if test_sanitizers
	# Kernel allocations come from the test-owned heap arena, which LeakSanitizer cannot track. Some lifecycle tests
	# intentionally leave scheduler-owned objects live until process exit, so only enable the address and UB checks.
	test_environment.set('ASAN_OPTIONS', 'detect_leaks=0')
endif

base_test_lib = static_library(
	'base_test_lib',
	base_sources + userspace_libc_sources,
	include_directories: test_inc,
	native: true,
	c_args: test_common_c_args,
	link_args: test_common_link_args,
	install: false,
)

hal_mock_sources = files(
	'mocks/base/heap.c',
	'mocks/base/heap_hooks.c',
	'mocks/base/display.c',
	'mocks/hal/cache.c',
	'mocks/hal/clock.c',
	'mocks/hal/cpu.c',
	'mocks/hal/hcf.c',
	'mocks/hal/interrupts.c',
	'mocks/hal/iommu.c',
	'mocks/hal/paging.c',
	'mocks/hal/userspace.c',
	'mocks/kernel/boot.c',
)
if platform == 'pc_x86_64'
	hal_mock_sources += files(
		'mocks/base/io_port.c',
		'mocks/hal/io_port.c',
	)
endif

core_test_lib = static_library(
	'core_test_lib',
	base_sources + core_sources + hal_mock_sources,
	include_directories: test_inc,
	native: true,
	c_args: test_common_c_args,
	link_args: test_common_link_args,
	install: false,
)

libyaml_test_inc = include_directories(
	'../third_party/libyaml',
	'../third_party/libyaml/libyaml',
	'../third_party/libyaml/libyaml/include',
	'../third_party/libyaml/libyaml/src',
)

libyaml_test_lib = static_library(
	'libyaml_test_lib',
	libyaml_sources,
	include_directories: libyaml_test_inc,
	native: true,
	c_args: test_common_c_args + ['-DHAVE_CONFIG_H=1'],
	link_args: test_common_link_args,
	install: false,
)

utf8proc_test_inc = include_directories('../third_party/utf8proc/utf8proc')

utf8proc_test_lib = static_library(
	'utf8proc_test_lib',
	utf8proc_sources,
	include_directories: utf8proc_test_inc,
	native: true,
	c_args: test_common_c_args + ['-DUTF8PROC_STATIC'],
	link_args: test_common_link_args,
	install: false,
)

mxml_test_inc = include_directories(
	'../third_party/mxml',
	'../third_party/mxml/mxml',
)

mxml_test_lib = static_library(
	'mxml_test_lib',
	mxml_sources,
	include_directories: mxml_test_inc,
	native: true,
	c_args: test_common_c_args + ['-Wno-implicit-fallthrough'],
	link_args: test_common_link_args,
	install: false,
)

freetype_test_inc = include_directories(
	'../third_party/freetype',
	'../third_party/freetype/freetype/include',
)

freetype_test_lib = static_library(
	'freetype_test_lib',
	freetype_sources,
	include_directories : freetype_test_inc,
	native : true,
	c_args : test_common_c_args + freetype_build_args,
	link_args : test_common_link_args,
	install : false,
)

kernel_capability_platform_sources = []
if platform == 'pc_x86_64'
	kernel_capability_platform_sources += files(
		'kernel_capability/io_port.c',
		'../kernel/src/capability/io_port.c',
	)
endif

test_suites = hosted_test_suites + [
	{
		'name': 'init',
		'sources': files(
			'init/arguments.c',
			'../userspace/programs/init/arguments.c',
			'../userspace/programs/init/supervisor_policy.c',
		),
		'link_with': base_test_lib,
		'include_directories': [include_directories('../userspace/include')],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'loader_lifecycle',
		'sources': files(
			'loader/lifecycle.c',
			'../userspace/programs/loader/lifecycle.c',
			'../userspace/programs/loader/load_plan.c',
			'../userspace/programs/loader/lib/program.c',
		),
		'link_with': base_test_lib,
		'include_directories': [
			include_directories('../userspace/include'),
			include_directories('../userspace/programs/loader/include'),
		],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'crash_qr',
		'sources': files(
			'crash/qr.c',
			'../kernel/src/crash_qr.c',
		) + qrcodegen_sources,
		'link_with': base_test_lib,
		'include_directories': [qrcodegen_inc],
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'crash_record',
		'sources': files(
			'crash/record.c',
			'mocks/base/display.c',
			'../kernel/src/crash_record.c',
		) + [kernel_build_config],
		'link_with': base_test_lib,
		'include_directories': [include_directories('../kernel')],
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'base_string',
		'sources': files(
			'base/string_test.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'base'],
	},
	{
		'name': 'base_math',
		'sources': files(
			'base/math_test.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'base'],
	},
	{
		'name': 'base_libc',
		'sources': files(
			'base/libc_test.c',
			'mocks/base/display.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'base'],
	},
	{
		'name': 'base_time',
		'sources': files(
			'base/time_test.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'base'],
	},
	{
		'name': 'core_time',
		'sources': files(
			'core/time_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'condvar',
		'sources': files(
			'core/condvar_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'mutex',
		'sources': files(
			'core/mutex_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'semaphore',
		'sources': files(
			'core/semaphore_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'ipc',
		'sources': files(
			'ipc/test_support.c',
			'ipc/signal.c',
			'ipc/interrupt.c',
			'ipc/ring_buffer.c',
			'ipc/channel_lifecycle.c',
			'ipc/capability_queue.c',
			'ipc/channel_state.c',
			'../kernel/src/capability/signal.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'capability',
		'sources': files(
			'capability/test_support.c',
			'capability/objects.c',
			'capability/capabilities.c',
			'capability/calls.c',
			'capability/authorization.c',
			'capability/delegation.c',
			'capability/revocation.c',
			'capability/lifecycle.c',
			'capability/target_lifetime.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'kernel_cmdline',
		'sources': files(
			'boot/cmdline.c',
			'../kernel/src/boot/cmdline.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'libyaml',
		'sources': files(
			'libyaml/yaml.c',
		),
		'include_directories': [libyaml_test_inc],
		'link_with': libyaml_test_lib,
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'utf8proc',
		'sources': files(
			'utf8proc/normalization.c',
		),
		'include_directories': [utf8proc_test_inc],
		'link_with': utf8proc_test_lib,
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'mxml',
		'sources': files(
			'mxml/xml.c',
		),
		'include_directories': [mxml_test_inc],
		'link_with': mxml_test_lib,
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'freetype',
		'sources': files(
			'freetype/freetype.c',
		),
		'include_directories': [freetype_test_inc],
		'link_with': freetype_test_lib,
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'rwlock',
		'sources': files(
			'core/rwlock_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'id_table',
		'sources': files(
			'heap/test_support.c',
			'core/id_table_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'sched',
		'sources': files(
			'sched/test_support.c',
			'sched/initialization.c',
			'sched/dispatch.c',
			'sched/preemption.c',
			'sched/placement.c',
			'sched/statistics.c',
			'sched/wait_queue.c',
			'sched/cancellation.c',
			'sched/sleep_interrupt.c',
			'sched/run_queue.c',
			'sched/lifecycle.c',
		),
		'suites': ['unit', 'core'],
	},

	{
		'name': 'kthread',
		'sources': files(
			'kthread/test_support.c',
			'kthread/initialization.c',
			'kthread/scheduling.c',
			'kthread/lifecycle.c',
			'kthread/park.c',
			'kthread/join.c',
			'kthread/cancellation.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'thread',
		'sources': files(
			'thread/test_support.c',
			'thread/initialization.c',
			'thread/lifecycle.c',
			'thread/cancellation.c',
			'thread/interrupt.c',
			'thread/reap.c',
			'thread/run_queue.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'uthread',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'uthread/test_support.c',
			'uthread/start.c',
			'uthread/current.c',
			'uthread/lifecycle.c',
			'uthread/arguments.c',
			'uthread/rollback.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'process',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'process/test_support.c',
			'process/creation.c',
			'process/threads.c',
			'process/lifecycle.c',
			'process/concurrency.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'cpu',
		'sources': files(
			'cpu/test_support.c',
			'cpu/topology.c',
			'cpu/state.c',
			'cpu/interrupts.c',
			'cpu/spinlock.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'syscall',
		'sources': files(
			'mocks/core/syscall_dispatch.c',
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'syscall/test_support.c',
			'syscall/basic.c',
			'syscall/capability.c',
			'syscall/capability_rollback.c',
			'syscall/time.c',
			'syscall/trace.c',
			'syscall/thread.c',
			'syscall/channel.c',
			'syscall/validation.c',
			'../kernel/src/syscall/capability.c',
			'../kernel/src/syscall/channel.c',
			'../kernel/src/syscall/misc.c',
			'../kernel/src/syscall/process.c',
			'../kernel/src/syscall/thread.c',
			'../kernel/src/syscall/time.c',
			'../kernel/src/syscall/trace.c',
			'../kernel/src/syscall/upcall.c',
			'../kernel/src/capability/signal.c',
		),
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'syscall_dispatch',
		'sources': files(
			'syscall/dispatch.c',
			'../kernel/src/syscall/syscall.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'elf_loader',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'elf_loader/test_support.c',
			'elf_loader/format.c',
			'elf_loader/segments.c',
			'elf_loader/rollback.c',
			'../kernel/src/elf_loader.c',
		),
		'c_args': elf_loader_test_c_args,
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'kernel_capability',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'syscall/test_support.c',
			'kernel_capability/test_support.c',
			'kernel_capability/acpi.c',
			'kernel_capability/memory.c',
			'kernel_capability/process.c',
			'kernel_capability/boot_resource.c',
			'kernel_capability/device_tree.c',
			'kernel_capability/serial.c',
			'kernel_capability/module.c',
			'kernel_capability/dma.c',
			'kernel_capability/interrupt.c',
			'kernel_capability/kernel_resource.c',
			'../kernel/src/capability/capability.c',
			'../kernel/src/capability/acpi.c',
			'../kernel/src/capability/address_space.c',
			'../kernel/src/capability/memory.c',
			'../kernel/src/capability/memory_allocator.c',
			'../kernel/src/capability/process.c',
			'../kernel/src/capability/thread.c',
			'../kernel/src/capability/boot_module.c',
			'../kernel/src/capability/boot_resource.c',
			'../kernel/src/capability/device_tree.c',
			'../kernel/src/capability/kernel_resource.c',
			'../kernel/src/capability/serial.c',
			'../kernel/src/capability/dma.c',
			'../kernel/src/capability/interrupt.c',
			'../kernel/src/capability/signal.c',
			'../kernel/src/syscall/capability.c',
		) + kernel_capability_platform_sources,
		'c_args': [
			'-DKERNEL_CAPABILITY_ACPI_TEST=1',
			'-DKERNEL_CAPABILITY_DMA_TEST=1',
			'-DKERNEL_CAPABILITY_INTERRUPT_TEST=1',
		],
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'pmm',
		'sources': files(
			'pmm/test_support.c',
			'pmm/allocation.c',
			'pmm/contiguous.c',
			'pmm/memory_map.c',
			'pmm/free.c',
			'pmm/concurrency.c',
		),
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'memory_backing',
		'sources': files(
			'memory_backing/test_support.c',
			'memory_backing/tree.c',
			'memory_backing/backing.c',
		),
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'memory',
		'sources': files(
			'memory_backing/test_support.c',
			'memory/memory.c',
		),
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'heap',
		'sources': files(
			'heap/test_support.c',
			'heap/allocation.c',
			'heap/strings.c',
			'heap/calloc_realloc.c',
			'heap/concurrency.c',
			'heap/coalescing.c',
			'heap/failure.c',
			'heap/growth.c',
		),
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'upcall_syscall',
		'sources': files(
			'core/upcall_syscall_test.c',
			'../kernel/src/syscall/upcall.c',
			'../kernel/src/syscall/user_frame.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'kernel'],
	},
	{
		'name': 'user_upcall',
		'sources': files(
			'core/user_upcall_test.c',
		),
		'suites': ['unit', 'core'],
	},
	{
		'name': 'exception_policy',
		'sources': files(
			'exception/policy.c',
			'../core/exception.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'core'],
	},
	{
		'name': 'exception_fault',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'exception/page_fault.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'user_return',
		'sources': files(
			'core/user_return_test.c',
			'../core/user_return.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'core'],
	},
	{
		'name': 'address_transfer',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'address_transfer/logical.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'address_space',
		'sources': files(
			'address_space/test_support.c',
			'address_space/mock_paging.c',
			'address_space/architecture.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'memory'],
	},
	{
		'name': 'paging_range',
		'sources': files('platform/paging_range_test.c'),
		'link_with': base_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'paging_ack',
		'sources': files('platform/paging_ack_test.c'),
		'link_with': core_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'cache_range',
		'sources': files('platform/cache_range_test.c'),
		'link_with': base_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'interrupt_policy',
		'sources': files('platform/interrupt_policy_test.c'),
		'link_with': core_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'paging_transaction',
		'sources': files(
			'platform/paging_transaction_test.c',
			'../platforms/paging_transaction.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'iommu_page_table',
		'sources': files(
			'platform/iommu_page_table_test.c',
			'dma/test_support.c',
			'../platforms/iommu_page_table.c',
			'../platforms/paging_transaction.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'riscv64_paging_policy',
		'sources': files('platform/riscv64/paging_policy_test.c'),
		'link_with': base_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'riscv64_rimt',
		'sources': files(
			'platform/riscv64/rimt_test.c',
			'../platforms/pc_riscv64/hal/iommu/rimt.c',
		),
		'link_with': base_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'x86_64_paging_policy',
		'sources': files('platform/x86_64/paging_policy_test.c'),
		'link_with': base_test_lib,
		'suites': ['unit', 'platform'],
	},
	{
		'name': 'device_manager_state',
		'sources': files(
			'device_manager_state_test.c',
			'../userspace/programs/device_manager/src/device.c',
		),
		'link_with': base_test_lib,
		'include_directories': [device_manager_test_inc],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'userspace_stdio',
		'sources': files(
			'userspace_stdio_test.c',
			'../userspace/runtime/stdio.c',
		),
		'link_with': [],
		'include_directories': [userspace_stdio_test_inc],
		'c_args': [
			'-UBASE_STDLIB_RENAME_ALLOC',
			'-fno-builtin',
			'-DRUNTIME_STDIO_TEST=1',
		],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'runtime_heap',
		'sources': files(
			'runtime_heap_test.c',
			'../base/libc/heap.c',
			'../base/libc/math.c',
			'../userspace/base/heap.c',
			'../userspace/runtime/heap.c',
		),
		'link_with': [],
		'include_directories': [runtime_heap_test_inc],
		'c_args': ['-DRUNTIME_HEAP_TEST=1'],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'runtime_capability_state',
		'sources': files(
			'runtime_capability_state_test.c',
			'../base/libc/string/strlcpy.c',
			'../userspace/runtime/filesystem.c',
			'../userspace/runtime/registry.c',
			'../userspace/system/display.c',
		),
		'link_with': [],
		'include_directories': [runtime_heap_test_inc],
		'c_args': ['-DRUNTIME_CAPABILITY_STATE_TEST=1'],
		'suites': ['unit', 'userspace'],
	},
	{
		'name': 'firmware_storage',
		'sources': files(
			'firmware_storage_test.c',
			'memory_backing/test_support.c',
			'../firmware/init.c',
		),
		'suites': ['unit', 'firmware', 'kernel'],
	},
	{
		'name': 'acpi',
		'sources': files(
			'acpi_test.c',
			'heap/test_support.c',
			'mocks/base/heap_hooks.c',
			'../firmware/acpi/acpi.c',
		),
		'link_with': base_test_lib,
		'c_args': ['-DFIRMWARE_INIT_TEST=1'],
		'suites': ['unit', 'firmware', 'kernel'],
	},
	{
		'name': 'dt',
		'sources': files(
			'dt_test.c',
			'heap/test_support.c',
			'mocks/base/heap_hooks.c',
			'../firmware/dt/device.c',
			'../firmware/dt/dt.c',
		),
		'link_with': base_test_lib,
		'c_args': ['-DFIRMWARE_INIT_TEST=1'],
		'suites': ['unit', 'firmware', 'kernel'],
	},
	{
		'name': 'iommu',
		'sources': files(
			'dma/iommu.c',
		),
		'suites': ['unit', 'hal'],
	},
	{
		'name': 'dma',
		'sources': files(
			'dma/test_support.c',
			'dma/dma.c',
		),
		'link_with': core_test_lib,
		'suites': ['unit', 'core'],
	},
]

if platform == 'pc_x86_64'
	test_suites += [
		{
			'name': 'x86_64_iommu_routing',
			'sources': files(
				'platform/x86_64/iommu_routing_test.c',
				'../platforms/pc_x86_64/hal/iommu/routing.c',
			),
			'link_with': base_test_lib,
			'c_args': ['-DPLATFORM_PC_X86_64'],
			'suites': ['unit', 'platform'],
		},
		{
			'name': 'io_port',
			'sources': files(
				'address_space/test_support.c',
				'address_space/mock_paging.c',
				'process/test_support.c',
				'io_port/state.c',
			),
			'suites': ['unit', 'core'],
		},
	]
endif

if build_machine.cpu_family() == 'aarch64'
	test_suites += [
		{
			'name': 'userspace_entry',
			'sources': files(
				'platform/userspace_entry_test.c',
				'../platforms/pc_aarch64/hal/userspace.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
		{
			'name': 'aarch64_exception_return',
			'sources': files(
				'platform/aarch64/exception_return_test.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
	]
endif

if build_machine.cpu_family() == 'riscv64'
	test_suites += [
		{
			'name': 'userspace_entry',
			'sources': files(
				'platform/userspace_entry_test.c',
				'../platforms/pc_riscv64/hal/userspace.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
	]
endif

if build_machine.cpu_family() == 'loongarch64'
	test_suites += [
		{
			'name': 'userspace_entry',
			'sources': files(
				'platform/userspace_entry_test.c',
				'../platforms/pc_loongarch64/hal/userspace.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
	]
endif

if build_machine.cpu_family() == 'x86_64'
	test_suites += [
		{
			'name': 'x86_64_boot',
			'sources': files(
				'boot/test_support.c',
				'boot/state.c',
				'boot/topology.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'boot', 'platform'],
		},
		{
			'name': 'x86_64_syscall',
			'sources': files(
				'platform/x86_64/syscall_test.c',
				'../platforms/pc_x86_64/hal/syscall.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
		{
			'name': 'riscv64_device_tree_consumption',
			'sources': files(
				'platform/riscv64/device_tree_consumption_test.c',
				'../platforms/pc_riscv64/hal/device_tree.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform', 'firmware'],
		},
		{
			'name': 'x86_64_userspace',
			'sources': files(
				'platform/x86_64/userspace_test.c',
				'../platforms/pc_x86_64/hal/userspace.c',
			),
			'link_with': base_test_lib,
			'suites': ['unit', 'platform'],
		},
	]
endif

foreach t : test_suites
	test_link_target = t.get('link_target', 'core')
	if test_link_target == 'base'
		test_link_with = base_test_lib
	elif test_link_target == 'core'
		test_link_with = core_test_lib
	else
		error('unknown hosted test link target: ' + test_link_target)
	endif
	test_link_with = t.get('link_with', test_link_with)

	exe = executable(
		t['name'] + '_test',
		sources: t['sources'],
		native: true,
		include_directories: [test_inc] + t.get('include_directories', []),
		dependencies: [criterion, threads],
		link_with: test_link_with,
		c_args: test_common_c_args + t.get('c_args', []),
		link_args: test_common_link_args,
		install: false,
	)

	test(
		t['name'],
		exe,
		suite: t.get('suites', ['unit']),
		timeout: t.get('timeout', 120),
		is_parallel: t.get('parallel', true),
		env: test_environment,
	)
endforeach
