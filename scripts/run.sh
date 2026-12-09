#!/usr/bin/env bash
set -euo pipefail

readonly ARCHES=(
	"x86_64"
	"aarch64"
	"riscv64"
	"loongarch64"
)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

usage() {
	cat <<'EOF'
Usage: run.sh [--test|-t | --kernel-selftest] [--test-name <name>] [--arch <arch> | --all] [--builddir <path>] [--build-root <path>] [--build-prefix <name>] [--iommu <kind>] [--boot-device <kind>] [--input-device <kind>] [--headless] [--debug] [--debug-port <port>] [--timeout <seconds>] [--profile] [--profile-output <path>] [--profile-timeout <seconds>] [-- <extra qemu args>]

Modes:
  Default mode         Launch QEMU. Requires --arch <arch> or --all.
  --test, -t           Run Meson tests for the current machine architecture.
  --kernel-selftest    Boot QEMU, watch serial output, and exit non-interactively
                       after the tests pass and their runner is reclaimed, or
                       immediately when an in-kernel failure is reported.
                       To limit the run to one suite, build the image first with
                       scripts/build.sh --kernel-selftests-suite <name>.

QEMU options:
  --arch <arch>        Target architecture (x86_64, aarch64, riscv64, loongarch64).
  --all                Launch QEMU for every architecture sequentially.
  --builddir <path>    Meson build directory to use for single-architecture
                       QEMU, hosted test, or kernel selftest runs.
                       Defaults to <repo>/build-<arch>.
  --build-root <path>  Directory that contains per-architecture build
                       directories. Defaults to the repository root.
  --build-prefix <name>
                       Prefix for per-architecture build directories under
                       --build-root. Defaults to build, producing build-<arch>.
  --headless           Disable the graphical display, including during profiling.
  --iommu <kind>       Select auto, none, vtd, amd, smmuv3, or riscv.
  --boot-device <kind> Select auto, sata, cdrom, or usb. auto uses QEMU's
                       firmware-visible CD-ROM and is the default.
  --input-device <kind>
                       Select ps2, hid, or none. PS/2 is available only on x86_64;
                       the default is selected per architecture.
  --debug              Pass --debug through to the QEMU launcher.
  --debug-port <port>  Pass --debug-port through to the QEMU launcher.
  --timeout <seconds>  Selftest mode timeout. Defaults to 30 seconds.
  --profile            Capture KTRACE_READY through QEMU and exit after conversion.
  --profile-output <path>
                       Perfetto-compatible JSON output path.
  --profile-timeout <seconds>
                       Maximum wait for a completed trace. Defaults to 30 seconds.

Test options:
  --test-name <name>   Run only the named Meson test (repeatable).

General:
  -h, --help           Show this help and exit.

Test arch resolution:
  Test mode detects the current machine architecture from uname(1) and uses
  the matching configured build directory. If the host architecture is not
  supported, the script exits with an error.

Examples:
  bash scripts/run.sh --arch x86_64
  bash scripts/run.sh --arch x86_64 --boot-device cdrom --input-device hid
  bash scripts/run.sh --arch riscv64 --input-device none
  bash scripts/run.sh --arch riscv64 --debug
  bash scripts/run.sh --all
  bash scripts/run.sh --arch x86_64 --builddir build-debug-x86_64
  bash scripts/run.sh --arch x86_64 --profile --profile-output traces/interactive.pftrace
  bash scripts/run.sh --arch x86_64 --profile --headless
  bash scripts/run.sh --all --build-prefix build-debug
  bash scripts/run.sh --test
  bash scripts/run.sh --test --builddir build-debug-x86_64
  bash scripts/run.sh -t --test-name pmm
  bash scripts/run.sh --kernel-selftest --arch x86_64 --headless
  bash scripts/run.sh --kernel-selftest --arch x86_64 --timeout 45
EOF
}

error() {
	echo "run.sh: $*" >&2
	exit 1
}

log() {
	echo "[run] $*"
}

need_cmd() {
	command -v "$1" >/dev/null 2>&1 || error "required tool '$1' not found in PATH"
}

abspath() {
	case "$1" in
		/*) printf '%s\n' "$1" ;;
		*) printf '%s/%s\n' "$(pwd)" "$1" ;;
	esac
}

validate_arch() {
	local arch="$1"
	local candidate

	for candidate in "${ARCHES[@]}"; do
		if [[ "$candidate" == "$arch" ]]; then
			return 0
		fi
	done

	error "unsupported architecture: ${arch}"
}

default_builddir_for_arch() {
	validate_arch "$1"
	printf '%s/%s-%s\n' "$BUILD_ROOT" "$BUILD_PREFIX" "$1"
}

host_arch() {
	local raw_arch

	raw_arch="$(uname -m 2>/dev/null || printf 'x86_64\n')"
	case "$raw_arch" in
		x86_64|amd64) printf '%s\n' "x86_64" ;;
		aarch64|arm64) printf '%s\n' "aarch64" ;;
		riscv64) printf '%s\n' "riscv64" ;;
		loongarch64|loong64) printf '%s\n' "loongarch64" ;;
		*) return 1 ;;
	esac
}

run_tests() {
	local arch="$1"
	local build_dir="$2"
	local -a meson_args
	local test_name

	[[ -d "$build_dir" ]] || error "build directory not found for ${arch}: ${build_dir}"

	meson_args=(
		test
		-C "$build_dir"
		--print-errorlogs
	)

	for test_name in "${TEST_NAMES[@]}"; do
		meson_args+=("$test_name")
	done

	log "running tests for ${arch} from ${build_dir}"
	(
		cd "$REPO_ROOT"
		meson "${meson_args[@]}"
	)
}

capture_qemu_profile() {
	local arch="$1"
	local build_dir="$2"
	local output="${PROFILE_OUTPUT:-${build_dir}/liestra-trace-${arch}.pftrace}"
	local -a command
	shift 2
	command=( bash "$@" --qmp-socket "@QMP_SOCKET@" )
	if (( ${#EXTRA_QEMU_ARGS[@]} > 0 )); then
		command+=( -- "${EXTRA_QEMU_ARGS[@]}" )
	fi

	need_cmd python3
	python3 "${SCRIPT_DIR}/ktrace.py" capture-qemu \
		--output "$(abspath "$output")" \
		--timeout "$PROFILE_TIMEOUT" \
		--cwd "$REPO_ROOT" \
		--kernel-elf "${build_dir}/kernel/liestra-${arch}.elf" \
		-- "${command[@]}"
}

run_qemu_for_arch() {
	local arch="$1"
	local build_dir="$2"
	local -a qemu_args

	qemu_args=(
		"${SCRIPT_DIR}/run_qemu.sh"
		--arch "$arch"
		--builddir "$build_dir"
		--iommu "$IOMMU_MODE"
		--boot-device "$BOOT_DEVICE"
		--input-device "$INPUT_DEVICE"
	)

	if (( HEADLESS )); then
		qemu_args+=( --headless )
	fi

	if (( DEBUG_MODE )); then
		qemu_args+=( --debug --debug-port "$DEBUG_PORT" )
	fi

	log "launching QEMU for ${arch} from ${build_dir}"
	if (( PROFILE_MODE )); then
		capture_qemu_profile "$arch" "$build_dir" "${qemu_args[@]}"
	else
		if (( ${#EXTRA_QEMU_ARGS[@]} > 0 )); then
			qemu_args+=( -- "${EXTRA_QEMU_ARGS[@]}" )
		fi
		(
			cd "$REPO_ROOT"
			bash "${qemu_args[@]}"
		)
	fi
}

stop_process() {
	local pid="$1"

	if ! kill -0 "$pid" >/dev/null 2>&1; then
		wait "$pid" 2>/dev/null || true
		return 0
	fi

	kill "$pid" >/dev/null 2>&1 || true
	for _ in 1 2 3 4 5; do
		if ! kill -0 "$pid" >/dev/null 2>&1; then
			wait "$pid" 2>/dev/null || true
			return 0
		fi
		sleep 1
	done

	kill -KILL "$pid" >/dev/null 2>&1 || true
	wait "$pid" 2>/dev/null || true
}

run_kernel_selftests() {
	local arch="$1"
	local build_dir="$2"
	local timeout_seconds="$3"
	local log_file="${build_dir}/liestra-selftest-${arch}.log"
	local qemu_pid=""
	local outcome="timeout"
	local qemu_status=0
	local deadline=0
	local -a qemu_args

	[[ -d "$build_dir" ]] || error "build directory not found for ${arch}: ${build_dir}"
	rm -f "$log_file"

	qemu_args=(
		"${SCRIPT_DIR}/run_qemu.sh"
		--arch "$arch"
		--builddir "$build_dir"
		--headless
		--iommu "$IOMMU_MODE"
		--boot-device "$BOOT_DEVICE"
		--input-device "$INPUT_DEVICE"
	)

	if (( DEBUG_MODE )); then
		qemu_args+=( --debug --debug-port "$DEBUG_PORT" )
	fi

	if (( ${#EXTRA_QEMU_ARGS[@]} > 0 )); then
		qemu_args+=( -- "${EXTRA_QEMU_ARGS[@]}" )
	fi

	log "running in-kernel selftests for ${arch} from ${build_dir}"
	(
		cd "$REPO_ROOT"
		bash "${qemu_args[@]}"
	) >"$log_file" 2>&1 &
	qemu_pid="$!"

	deadline=$((SECONDS + timeout_seconds))
	while :; do
		if [[ -f "$log_file" ]] && grep -Fq "selftest: result: PASS" "$log_file" \
				&& grep -Fq "selftest: runner reclaimed" "$log_file"; then
			outcome="pass"
			break
		fi
		if [[ -f "$log_file" ]] && grep -Fq "selftest: result: FAIL" "$log_file"; then
			outcome="fail"
			break
		fi
		if ! kill -0 "$qemu_pid" >/dev/null 2>&1; then
			wait "$qemu_pid" || qemu_status=$?
			outcome="exited"
			break
		fi
		if (( SECONDS >= deadline )); then
			outcome="timeout"
			break
		fi
		sleep 1
	done

	stop_process "$qemu_pid"
	[[ -f "$log_file" ]] && cat "$log_file"

	case "$outcome" in
		pass)
			log "in-kernel selftests passed for ${arch}"
			return 0
			;;
		fail)
			error "in-kernel selftests failed for ${arch}"
			;;
		exited)
			error "QEMU exited before selftests completed for ${arch} (status ${qemu_status})"
			;;
		timeout)
			error "timed out after ${timeout_seconds}s waiting for in-kernel selftests on ${arch}"
			;;
		*)
			error "unexpected selftest outcome: ${outcome}"
			;;
	esac
}

DO_TEST=0
DO_KERNEL_SELFTEST=0
TARGET_ARCH=""
ALL_ARCHES=0
BUILD_DIR=""
BUILD_ROOT="$REPO_ROOT"
BUILD_PREFIX="build"
DEBUG_MODE=0
DEBUG_PORT=1234
DEBUG_PORT_SET=0
HEADLESS=0
IOMMU_MODE="auto"
BOOT_DEVICE="auto"
BOOT_DEVICE_SET=0
INPUT_DEVICE="auto"
INPUT_DEVICE_SET=0
SELFTEST_TIMEOUT=30
TEST_NAMES=()
EXTRA_QEMU_ARGS=()
PROFILE_MODE=0
PROFILE_OUTPUT=""
PROFILE_TIMEOUT=30

while [[ $# -gt 0 ]]; do
	case "$1" in
		--test|-t)
			DO_TEST=1
			shift
			;;
		--kernel-selftest)
			DO_KERNEL_SELFTEST=1
			shift
			;;
		--arch)
			[[ $# -ge 2 ]] || error "missing value for --arch"
			TARGET_ARCH="$2"
			shift 2
			;;
		--arch=*)
			TARGET_ARCH="${1#*=}"
			shift
			;;
		--all)
			ALL_ARCHES=1
			shift
			;;
		--builddir)
			[[ $# -ge 2 ]] || error "missing value for --builddir"
			BUILD_DIR="$2"
			shift 2
			;;
		--builddir=*)
			BUILD_DIR="${1#*=}"
			shift
			;;
		--build-root)
			[[ $# -ge 2 ]] || error "missing value for --build-root"
			BUILD_ROOT="$2"
			shift 2
			;;
		--build-root=*)
			BUILD_ROOT="${1#*=}"
			shift
			;;
		--build-prefix)
			[[ $# -ge 2 ]] || error "missing value for --build-prefix"
			BUILD_PREFIX="$2"
			shift 2
			;;
		--build-prefix=*)
			BUILD_PREFIX="${1#*=}"
			shift
			;;
		--headless)
			HEADLESS=1
			shift
			;;
		--iommu)
			[[ $# -ge 2 ]] || error "missing value for --iommu"
			IOMMU_MODE="$2"
			shift 2
			;;
		--iommu=*)
			IOMMU_MODE="${1#*=}"
			shift
			;;
		--boot-device)
			[[ $# -ge 2 ]] || error "missing value for --boot-device"
			BOOT_DEVICE="$2"
			BOOT_DEVICE_SET=1
			shift 2
			;;
		--boot-device=*)
			BOOT_DEVICE="${1#*=}"
			BOOT_DEVICE_SET=1
			shift
			;;
		--input-device)
			[[ $# -ge 2 ]] || error "missing value for --input-device"
			INPUT_DEVICE="$2"
			INPUT_DEVICE_SET=1
			shift 2
			;;
		--input-device=*)
			INPUT_DEVICE="${1#*=}"
			INPUT_DEVICE_SET=1
			shift
			;;
		--test-name)
			[[ $# -ge 2 ]] || error "missing value for --test-name"
			TEST_NAMES+=( "$2" )
			shift 2
			;;
		--test-name=*)
			TEST_NAMES+=( "${1#*=}" )
			shift
			;;
		--debug)
			DEBUG_MODE=1
			shift
			;;
		--debug-port)
			[[ $# -ge 2 ]] || error "missing value for --debug-port"
			DEBUG_PORT="$2"
			DEBUG_PORT_SET=1
			shift 2
			;;
		--debug-port=*)
			DEBUG_PORT="${1#*=}"
			DEBUG_PORT_SET=1
			shift
			;;
		--timeout)
			[[ $# -ge 2 ]] || error "missing value for --timeout"
			SELFTEST_TIMEOUT="$2"
			shift 2
			;;
		--timeout=*)
			SELFTEST_TIMEOUT="${1#*=}"
			shift
			;;
		--profile)
			PROFILE_MODE=1
			shift
			;;
		--profile-output)
			[[ $# -ge 2 ]] || error "missing value for --profile-output"
			PROFILE_OUTPUT="$2"
			shift 2
			;;
		--profile-output=*)
			PROFILE_OUTPUT="${1#*=}"
			shift
			;;
		--profile-timeout)
			[[ $# -ge 2 ]] || error "missing value for --profile-timeout"
			PROFILE_TIMEOUT="$2"
			shift 2
			;;
		--profile-timeout=*)
			PROFILE_TIMEOUT="${1#*=}"
			shift
			;;
		--)
			shift
			EXTRA_QEMU_ARGS=( "$@" )
			break
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			error "unknown argument: $1"
			;;
	esac
done

case "$BOOT_DEVICE" in
	auto|sata|cdrom|usb) ;;
	*) error "unsupported boot device: $BOOT_DEVICE (expected auto, sata, cdrom, or usb)" ;;
esac

case "$INPUT_DEVICE" in
	auto|ps2|hid|none) ;;
	*) error "unsupported input device: $INPUT_DEVICE (expected ps2, hid, or none)" ;;
esac

if (( ALL_ARCHES )) && [[ -n "$TARGET_ARCH" ]]; then
	error "use either --arch <arch> or --all, not both"
fi

if (( PROFILE_MODE )) && (( ALL_ARCHES )); then
	error "--profile currently requires one --arch target"
fi
if (( PROFILE_MODE )) && (( DO_TEST || DO_KERNEL_SELFTEST )); then
	error "--profile is only available in normal QEMU mode"
fi
if [[ -n "$PROFILE_OUTPUT" ]] && (( ! PROFILE_MODE )); then
	error "--profile-output requires --profile"
fi
if (( PROFILE_MODE )) && [[ ! "$PROFILE_TIMEOUT" =~ ^[1-9][0-9]*$ ]]; then
	error "--profile-timeout requires a positive integer"
fi

if (( ALL_ARCHES )) && [[ -n "$BUILD_DIR" ]]; then
	error "--builddir cannot be combined with --all; use --build-root and/or --build-prefix instead"
fi

if [[ -n "$BUILD_DIR" ]] && [[ "$BUILD_ROOT" != "$REPO_ROOT" ]]; then
	error "use either --builddir or --build-root, not both"
fi

if [[ -n "$BUILD_DIR" ]] && [[ "$BUILD_PREFIX" != "build" ]]; then
	error "use either --builddir or --build-prefix, not both"
fi

[[ -n "$BUILD_PREFIX" ]] || error "--build-prefix requires a non-empty value"

BUILD_ROOT="$(abspath "$BUILD_ROOT")"
if [[ -n "$BUILD_DIR" ]]; then
	BUILD_DIR="$(abspath "$BUILD_DIR")"
fi

if (( DO_TEST )) && (( DO_KERNEL_SELFTEST )); then
	error "use either --test or --kernel-selftest, not both"
fi

if (( DO_TEST )); then
	[[ -z "$TARGET_ARCH" ]] || error "--arch is not used in test mode"
	(( ! ALL_ARCHES )) || error "--all is not used in test mode"
	(( ! HEADLESS )) || error "--headless is not used in test mode"
	(( ! DEBUG_MODE )) || error "--debug is not used in test mode"
	(( ! DEBUG_PORT_SET )) || error "--debug-port is not used in test mode"
	(( ! BOOT_DEVICE_SET )) || error "--boot-device is not used in test mode"
	(( ! INPUT_DEVICE_SET )) || error "--input-device is not used in test mode"
	[[ "$SELFTEST_TIMEOUT" == "30" ]] || error "--timeout is not used in test mode"
	(( ${#EXTRA_QEMU_ARGS[@]} == 0 )) || error "extra QEMU arguments are not used in test mode"

	TARGET_ARCH="$(host_arch)" || error "unsupported host architecture for tests: $(uname -m 2>/dev/null || printf 'unknown')"
	if [[ -z "$BUILD_DIR" ]]; then
		BUILD_DIR="$(default_builddir_for_arch "$TARGET_ARCH")"
	fi
	run_tests "$TARGET_ARCH" "$BUILD_DIR"
elif (( DO_KERNEL_SELFTEST )); then
	(( ! ALL_ARCHES )) || error "--all is not used in kernel selftest mode"
	(( ${#TEST_NAMES[@]} == 0 )) || error "--test-name is only valid with --test"
	[[ -n "$TARGET_ARCH" ]] || error "--kernel-selftest requires --arch <arch>"

	validate_arch "$TARGET_ARCH"
	if [[ -z "$BUILD_DIR" ]]; then
		BUILD_DIR="$(default_builddir_for_arch "$TARGET_ARCH")"
	fi
	run_kernel_selftests "$TARGET_ARCH" "$BUILD_DIR" "$SELFTEST_TIMEOUT"
else
	(( ${#TEST_NAMES[@]} == 0 )) || error "--test-name requires --test or -t"
	if (( ALL_ARCHES )) && [[ "$INPUT_DEVICE" == "ps2" ]]; then
		error "--input-device ps2 cannot be combined with --all because PS/2 is available only on x86_64"
	fi
	if (( DEBUG_MODE )) && [[ -z "$TARGET_ARCH" ]] && (( ! ALL_ARCHES )); then
		error "--debug requires --arch <arch> or --all"
	fi
	if (( DEBUG_PORT_SET )) && [[ -z "$TARGET_ARCH" ]] && (( ! ALL_ARCHES )); then
		error "--debug-port requires --arch <arch> or --all"
	fi
	if [[ -z "$TARGET_ARCH" ]] && (( ! ALL_ARCHES )); then
		error "missing target selection; use --arch <arch> to launch one target or --all to launch every target"
	fi
	if (( ALL_ARCHES )); then
		for arch in "${ARCHES[@]}"; do
			run_qemu_for_arch "$arch" "$(default_builddir_for_arch "$arch")"
		done
	else
		validate_arch "$TARGET_ARCH"
		if [[ -z "$BUILD_DIR" ]]; then
			BUILD_DIR="$(default_builddir_for_arch "$TARGET_ARCH")"
		fi
		run_qemu_for_arch "$TARGET_ARCH" "$BUILD_DIR"
	fi
fi
