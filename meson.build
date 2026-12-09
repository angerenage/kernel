project('liestra', 'c',
	version : '0.1.0',
	default_options : ['warning_level=2', 'buildtype=debug']
)

fs = import('fs')

platform = get_option('platform')
kernel_selftests = get_option('kernel_selftests')
kernel_selftests_autorun = get_option('kernel_selftests_autorun')
kernel_selftests_suite = get_option('kernel_selftests_suite')
kernel_selftests_iommu = get_option('kernel_selftests_iommu')
kernel_boot_debug = get_option('kernel_boot_debug')
kernel_trace = get_option('kernel_trace')
kernel_trace_duration_ms = get_option('kernel_trace_duration_ms')
kernel_trace_buffer_kb = get_option('kernel_trace_buffer_kb')
kernel_trace_transport = get_option('kernel_trace_transport')
crash_server_url = get_option('crash_server_url')
test_sanitizers = get_option('test_sanitizers')

if test_sanitizers and not get_option('tests')
	error('test_sanitizers requires -Dtests=true')
endif

if kernel_selftests_autorun and not kernel_selftests
	error('kernel_selftests_autorun requires -Dkernel_selftests=true')
endif

if kernel_selftests_suite != '' and not kernel_selftests
	error('kernel_selftests_suite requires -Dkernel_selftests=true')
endif

if kernel_selftests_iommu != '' and not kernel_selftests
	error('kernel_selftests_iommu requires -Dkernel_selftests=true')
endif

if not ['', 'none', 'vtd', 'amd', 'smmuv3', 'riscv', 'loongarch-v1'].contains(kernel_selftests_iommu)
	error('kernel_selftests_iommu must be none, vtd, amd, smmuv3, riscv, or loongarch-v1')
endif

if crash_server_url != '' and not crash_server_url.startswith('https://') and not crash_server_url.startswith('http://')
	error('crash_server_url must be empty or start with http:// or https://')
endif

foreach forbidden : ['"', ' ', '\t', '\n', '\r', '?', '#']
	if crash_server_url.contains(forbidden)
		error('crash_server_url must not contain quotes or newlines')
	endif
endforeach

foreach whitespace : [' ', '\t', '\n', '\r']
	if kernel_selftests_suite.contains(whitespace)
		error('kernel_selftests_suite must not contain whitespace')
	endif
endforeach

freestanding_c_args = [
	'-ffreestanding', '-fno-builtin', '-nostdinc',
]

hosted_test_suites = []
license_files = []

subdir('toolchain/meson')

platform_kernel_objects = []
platform_kernel_c_args = []
platform_userspace_c_args = []
platform_kernel_link_args = []
platform_limine_arch = ''

subdir('base')
subdir('core')
subdir('boot')
subdir('firmware')
subdir('platforms/' + platform)
subdir('third_party/utf8proc')
subdir('third_party/libyaml')
subdir('third_party/mxml')
subdir('third_party/commit_mono')
subdir('third_party/freetype')
subdir('third_party/qrcodegen')
subdir('third_party/uacpi')
subdir('userspace')
subdir('kernel')

if get_option('tests')
	subdir('test')
endif

alias_target('kernel', [kernel_elf])

bash = find_program('bash', required : true)
limine_script = files('scripts/make_limine_image.sh')
limine_cmdline = ''
if kernel_boot_debug
	limine_cmdline += 'loglevel=debug'
endif
if kernel_trace
	limine_cmdline += (limine_cmdline == '' ? '' : ' ') + 'kernel.trace=1'
	limine_cmdline += ' kernel.trace.duration_ms=' + kernel_trace_duration_ms.to_string()
	limine_cmdline += ' kernel.trace.transport=' + kernel_trace_transport
endif
if kernel_selftests_autorun or kernel_selftests_suite != ''
	limine_cmdline += (limine_cmdline == '' ? '' : ' ') + 'kernel.selftest=1'
endif
if kernel_selftests_suite != ''
	limine_cmdline += ' kernel.selftest.suite=' + kernel_selftests_suite
endif
if kernel_selftests_iommu != ''
	limine_cmdline += ' kernel.selftest.iommu=' + kernel_selftests_iommu
endif

limine_conf_data = configuration_data()
limine_conf_data.set('KERNEL_BOOT_CMDLINE', limine_cmdline)

limine_config = configure_file(
	input : 'boot/limine.conf.in',
	output : 'limine.conf',
	configuration : limine_conf_data,
)

limine_module_args = []
foreach userspace_module : userspace_boot_modules
	limine_module_args += ['--module', userspace_module]
endforeach

license_files += [
	[files('LICENSE.md')[0], 'Liestra/LICENSE.md'],
	[files('LICENSES/GPL-2.0-only.txt')[0], 'Liestra/LICENSES/GPL-2.0-only.txt'],
	[files('LICENSES/BSD-3-Clause.txt')[0], 'Liestra/LICENSES/BSD-3-Clause.txt'],
	[files('THIRD_PARTY_NOTICES.md')[0], 'Liestra/THIRD_PARTY_NOTICES.md'],
]

root_filesystem_args = []
foreach userspace_program : userspace_root_programs
	root_filesystem_args += ['--root-file', userspace_program, 'bin/' + userspace_program.name()]
endforeach
foreach root_file : userspace_root_files
	root_filesystem_args += ['--root-file', root_file[0], root_file[1]]
endforeach

iso_file_args = []
foreach license_file : license_files
	root_filesystem_args += ['--root-file', license_file[0], 'share/licenses/' + license_file[1]]
	iso_file_args += ['--iso-file', license_file[0], 'licenses/' + license_file[1]]
endforeach

limine_image = custom_target('limine_image',
	input : kernel_elf,
	output : 'liestra-' + platform_limine_arch + '.iso',
	command : [
		bash,
		limine_script[0],
		'--arch', platform_limine_arch,
		'--kernel', '@INPUT@',
		'--config', limine_config,
		'--output', '@OUTPUT@',
		'--builddir', meson.project_build_root(),
	] + limine_module_args + root_filesystem_args + iso_file_args,
	depend_files : [limine_config, limine_script[0]],
	build_by_default : true
)

alias_target('image', [limine_image])
