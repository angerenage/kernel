#!/usr/bin/env bash
set -euo pipefail

usage() {
	cat <<'EOF'
Usage: run_qemu.sh --arch <arch> [--builddir <path>] [--build-root <path>] [--build-prefix <name>] [--iommu <kind>] [--boot-device <kind>] [--input-device <kind>] [--headless] [--debug] [--debug-port <port>] [--qmp-socket <path>] [-- <extra qemu args>]

Required arguments:
  --arch        Target architecture (x86_64, aarch64, riscv64, loongarch64).

Optional arguments:
  --builddir    Meson build directory containing liestra-<arch>.iso.
                Defaults to <repo>/build-<arch>.
  --build-root  Directory that contains per-architecture build directories.
                Defaults to the repository root.
  --build-prefix
                Prefix for per-architecture build directories under
                --build-root. Defaults to build, producing build-<arch>.
  --headless    Disable graphical display and keep serial on stdio.
  --iommu       IOMMU model: auto, none, vtd, amd, smmuv3, or riscv.
                auto enables the native emulated model when one exists.
  --boot-device Select auto, sata, cdrom, or usb. auto uses QEMU's firmware-
                visible CD-ROM and is the default on every architecture.
  --input-device
                Select ps2, hid, or none. PS/2 is available only on x86_64;
                the default is ps2 on x86_64 and hid elsewhere.
  --debug       Start QEMU paused with a GDB stub on localhost and enable
                QEMU debug logging in the build directory.
  --debug-port  TCP port to use for the GDB stub in --debug mode.
                Defaults to 1234.
  --qmp-socket  Listen for a QMP client on this Unix-domain socket.

Optional environment:
  QEMU_FIRMWARE_DIR
                Directory containing edk2 firmware images. When unset, the
                script searches common locations relative to the QEMU binary.
EOF
}

error() {
	echo "run_qemu.sh: $*" >&2
	exit 1
}

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

abspath() {
	case "$1" in
		/*) printf '%s\n' "$1" ;;
		*) printf '%s/%s\n' "$(pwd)" "$1" ;;
	esac
}

to_native_path() {
	local path="$1"
	local drive=""
	local rest=""

	if command -v cygpath >/dev/null 2>&1; then
		cygpath -w "$path"
		return 0
	fi

	case "$path" in
		/mnt/[a-zA-Z]/*)
			drive="${path#/mnt/}"
			drive="${drive%%/*}"
			rest="${path#/mnt/${drive}/}"
			rest="${rest//\//\\}"
			printf '%s:\\%s\n' "${drive^^}" "$rest"
			return 0
			;;
		/[a-zA-Z]/*)
			drive="${path#/}"
			drive="${drive%%/*}"
			rest="${path#/${drive}/}"
			rest="${rest//\//\\}"
			printf '%s:\\%s\n' "${drive^^}" "$rest"
			return 0
			;;
		*)
			printf '%s\n' "$path"
			return 0
			;;
	esac
}

resolve_cmd() {
	local base_name="$1"

	if command -v "$base_name" >/dev/null 2>&1; then
		command -v "$base_name"
		return 0
	fi

	if command -v "${base_name}.exe" >/dev/null 2>&1; then
		command -v "${base_name}.exe"
		return 0
	fi

	return 1
}

default_builddir_for_arch() {
	case "$1" in
		x86_64|aarch64|riscv64|loongarch64)
			printf '%s/%s-%s\n' "$BUILD_ROOT" "$BUILD_PREFIX" "$1"
			;;
		*)
			error "unsupported architecture: $1"
			;;
	esac
}

find_firmware() {
	local qemu_bin="$1"
	local target_arch="$2"
	local candidate
	local firmware_name
	local candidate_dir

	shift 2

	for firmware_name in "$@"; do
		while IFS= read -r candidate_dir; do
			candidate="${candidate_dir}/${firmware_name}"
			if [[ -f "$candidate" ]]; then
				printf '%s\n' "$candidate"
				return 0
			fi
		done < <(firmware_search_dirs "$qemu_bin" "$target_arch" "$firmware_name")
	done

	return 1
}

firmware_arch_dir_suffixes() {
	case "$1" in
		aarch64)
			printf '%s\n' "AAVMF" "qemu-efi-aarch64" "edk2/aarch64"
			;;
		riscv64)
			printf '%s\n' "qemu-efi-riscv64" "edk2/riscv64"
			;;
		loongarch64)
			printf '%s\n' "qemu-efi-loongarch64" "edk2/loongarch64"
			;;
	esac
}

firmware_name_requires_arch_dir() {
	case "$1" in
		QEMU_EFI.fd)
			return 0
			;;
		*)
			return 1
			;;
	esac
}

firmware_search_dirs() {
	local qemu_bin="$1"
	local target_arch="$2"
	local firmware_name="$3"
	local qemu_dir
	local base_dir
	local suffix
	local -a arch_dir_suffixes=()

	qemu_dir="$(cd "$(dirname "$qemu_bin")" && pwd)"
	mapfile -t arch_dir_suffixes < <(firmware_arch_dir_suffixes "$target_arch")

	if [[ -n "${QEMU_FIRMWARE_DIR:-}" ]]; then
		printf '%s\n' "$QEMU_FIRMWARE_DIR"
		for suffix in "${arch_dir_suffixes[@]}"; do
			printf '%s\n' "${QEMU_FIRMWARE_DIR}/${suffix}"
		done
	fi

	if ! firmware_name_requires_arch_dir "$firmware_name"; then
		printf '%s\n' \
			"${qemu_dir}/share" \
			"${qemu_dir}/../share" \
			/usr/share/qemu \
			/usr/share \
			/usr/local/share/qemu \
			/usr/local/share \
			/mingw64/share/qemu \
			/mingw64/share
	fi

	for base_dir in "${qemu_dir}/share" "${qemu_dir}/../share" /usr/share /usr/local/share /mingw64/share; do
		for suffix in "${arch_dir_suffixes[@]}"; do
			printf '%s\n' "${base_dir}/${suffix}"
		done
	done
}

TARGET_ARCH=""
BUILD_DIR=""
BUILD_ROOT="$REPO_ROOT"
BUILD_PREFIX="build"
DEBUG_MODE=0
DEBUG_PORT=1234
HEADLESS=0
IOMMU_MODE="auto"
EXTRA_ARGS=()
QMP_SOCKET=""
BOOT_DEVICE="auto"
INPUT_DEVICE="auto"

while [[ $# -gt 0 ]]; do
	case "$1" in
		--arch)
			TARGET_ARCH="$2"
			shift 2
			;;
		--builddir)
			BUILD_DIR="$2"
			shift 2
			;;
		--builddir=*)
			BUILD_DIR="${1#*=}"
			shift
			;;
		--build-root)
			BUILD_ROOT="$2"
			shift 2
			;;
		--build-root=*)
			BUILD_ROOT="${1#*=}"
			shift
			;;
		--build-prefix)
			BUILD_PREFIX="$2"
			shift 2
			;;
		--build-prefix=*)
			BUILD_PREFIX="${1#*=}"
			shift
			;;
		--debug)
			DEBUG_MODE=1
			shift 1
			;;
		--headless)
			HEADLESS=1
			shift 1
			;;
		--boot-device)
			[[ $# -ge 2 ]] || error "missing value for --boot-device"
			BOOT_DEVICE="$2"
			shift 2
			;;
		--boot-device=*)
			BOOT_DEVICE="${1#*=}"
			shift
			;;
		--input-device)
			[[ $# -ge 2 ]] || error "missing value for --input-device"
			INPUT_DEVICE="$2"
			shift 2
			;;
		--input-device=*)
			INPUT_DEVICE="${1#*=}"
			shift
			;;
		--iommu)
			IOMMU_MODE="$2"
			shift 2
			;;
		--iommu=*)
			IOMMU_MODE="${1#*=}"
			shift
			;;
		--debug-port)
			DEBUG_PORT="$2"
			shift 2
			;;
		--qmp-socket)
			[[ $# -ge 2 ]] || error "missing value for --qmp-socket"
			QMP_SOCKET="$(abspath "$2")"
			shift 2
			;;
		--)
			shift
			EXTRA_ARGS=("$@")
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

[[ -n "$TARGET_ARCH" ]] || error "missing required argument --arch"

case "$BOOT_DEVICE" in
	auto|sata|cdrom|usb) ;;
	*) error "unsupported boot device: $BOOT_DEVICE (expected auto, sata, cdrom, or usb)" ;;
esac

case "$INPUT_DEVICE" in
	auto|ps2|hid|none) ;;
	*) error "unsupported input device: $INPUT_DEVICE (expected ps2, hid, or none)" ;;
esac

if [[ -n "$BUILD_DIR" ]] && [[ "$BUILD_ROOT" != "$REPO_ROOT" ]]; then
	error "use either --builddir or --build-root, not both"
fi

if [[ -n "$BUILD_DIR" ]] && [[ "$BUILD_PREFIX" != "build" ]]; then
	error "use either --builddir or --build-prefix, not both"
fi

[[ -n "$BUILD_PREFIX" ]] || error "--build-prefix requires a non-empty value"

BUILD_ROOT="$(abspath "$BUILD_ROOT")"
if [[ -z "$BUILD_DIR" ]]; then
	BUILD_DIR="$(default_builddir_for_arch "$TARGET_ARCH")"
fi

BUILD_DIR="$(abspath "$BUILD_DIR")"
ISO_PATH="${BUILD_DIR}/liestra-${TARGET_ARCH}.iso"
[[ -f "$ISO_PATH" ]] || error "kernel ISO not found: $ISO_PATH (use --builddir <path> if you are not using the default build-${TARGET_ARCH} directory)"
DEBUG_LOG_PATH="${BUILD_DIR}/qemu-${TARGET_ARCH}.debug.log"

firmware_names=()
firmware_vars_names=()
qemu_name=""
qemu_bin=""
qemu_args=()

case "$TARGET_ARCH" in
	x86_64)
		qemu_name="qemu-system-x86_64"
		qemu_args=(
			-M q35
			-smp 4
			-m 2G
			-serial stdio
			-no-reboot
			-no-shutdown
		)
		case "$IOMMU_MODE" in
			auto|vtd) qemu_args+=( -device intel-iommu,intremap=off ) ;;
			amd) qemu_args+=( -device amd-iommu,dma-remap=on,intremap=off ) ;;
			none) ;;
			*) error "IOMMU model '$IOMMU_MODE' is not supported on x86_64" ;;
		esac
		;;
	aarch64)
		qemu_name="qemu-system-aarch64"
		firmware_names=("edk2-aarch64-code.fd" "AAVMF_CODE.fd" "QEMU_EFI.fd")
		qemu_args=(
			-M virt,iommu=smmuv3
			-smp 4
			-cpu cortex-a72
			-m 2G
			-device ramfb
			-serial stdio
			-no-reboot
			-no-shutdown
		)
		case "$IOMMU_MODE" in
			auto|smmuv3) ;;
			none) qemu_args[1]="virt" ;;
			*) error "IOMMU model '$IOMMU_MODE' is not supported on aarch64" ;;
		esac
		;;
	riscv64)
		qemu_name="qemu-system-riscv64"
		firmware_names=("edk2-riscv-code.fd" "RISCV_VIRT_CODE.fd")
		firmware_vars_names=("edk2-riscv-vars.fd" "RISCV_VIRT_VARS.fd")
		qemu_args=(
			-M virt,acpi=off,pflash0=pflash0,pflash1=pflash1,iommu-sys=on
			-smp 4
			-cpu rv64,v=true,vlen=128,elen=64
			-m 2G
			-serial stdio
			-no-reboot
			-no-shutdown
		)
		case "$IOMMU_MODE" in
			auto|riscv) qemu_args+=( -device virtio-gpu-pci ) ;;
			none)
				qemu_args[1]="virt,acpi=off,pflash0=pflash0,pflash1=pflash1"
				qemu_args+=( -device ramfb )
				;;
			*) error "IOMMU model '$IOMMU_MODE' is not supported on riscv64" ;;
		esac
		;;
	loongarch64)
		qemu_name="qemu-system-loongarch64"
		firmware_names=("edk2-loongarch64-code.fd" "LOONGARCH_VIRT_CODE.fd" "QEMU_EFI.fd")
		qemu_args=(
			-M virt
			-smp 4
			-cpu la464
			-m 2G
			-device ramfb
			-serial stdio
			-no-reboot
			-no-shutdown
		)
		case "$IOMMU_MODE" in
			auto|none) ;;
			*) error "QEMU does not provide a LoongArch IOMMU model" ;;
		esac
		;;
	*)
		error "unsupported architecture: $TARGET_ARCH"
		;;
esac

if [[ "$INPUT_DEVICE" == "auto" ]]; then
	case "$TARGET_ARCH" in
		x86_64) INPUT_DEVICE="ps2" ;;
		*) INPUT_DEVICE="hid" ;;
	esac
fi

if [[ "$INPUT_DEVICE" == "ps2" && "$TARGET_ARCH" != "x86_64" ]]; then
	error "PS/2 input is supported only on x86_64"
fi

if [[ "$BOOT_DEVICE" == "usb" || "$INPUT_DEVICE" == "hid" ]]; then
	qemu_args+=( -device qemu-xhci,id=xhci )
fi

case "$BOOT_DEVICE" in
	auto)
		qemu_args+=( -cdrom "$ISO_PATH" )
		;;
	sata)
		qemu_args+=(
			-device ich9-ahci,id=ahci
			-drive file="$ISO_PATH",if=none,id=boot_disk,format=raw,snapshot=on
			-device ide-hd,drive=boot_disk,bus=ahci.0
		)
		;;
	cdrom)
		qemu_args+=(
			-device ich9-ahci,id=ahci
			-drive file="$ISO_PATH",if=none,id=boot_disk,format=raw,media=cdrom,readonly=on
			-device ide-cd,drive=boot_disk,bus=ahci.0
		)
		;;
	usb)
		qemu_args+=(
			-drive file="$ISO_PATH",if=none,id=boot_disk,format=raw,snapshot=on
			-device usb-storage,drive=boot_disk,bus=xhci.0
		)
		;;
esac

if [[ "$INPUT_DEVICE" == "hid" ]]; then
	qemu_args+=(
		-device usb-kbd,bus=xhci.0
		-device usb-mouse,bus=xhci.0
	)
fi

qemu_bin="$(resolve_cmd "$qemu_name")" || error "required tool '$qemu_name' not found in PATH"

if (( ${#firmware_names[@]} > 0 )); then
	firmware_path="$(find_firmware "$qemu_bin" "$TARGET_ARCH" "${firmware_names[@]}")" || error \
		"firmware '${firmware_names[*]}' not found; set QEMU_FIRMWARE_DIR or install the edk2 firmware package"

	if [[ "$TARGET_ARCH" == "riscv64" ]]; then
		firmware_vars_template="$(find_firmware "$qemu_bin" "$TARGET_ARCH" "${firmware_vars_names[@]}")" || error \
			"firmware '${firmware_vars_names[*]}' not found; set QEMU_FIRMWARE_DIR or install the edk2 firmware package"
		firmware_vars_path="${BUILD_DIR}/${firmware_vars_names[0]}"
		if [[ ! -f "$firmware_vars_path" ]]; then
			cat "$firmware_vars_template" > "$firmware_vars_path"
		fi
		chmod u+w "$firmware_vars_path" 2>/dev/null || true
		qemu_args=(
			-blockdev "node-name=pflash0,driver=file,read-only=on,filename=${firmware_path}"
			-blockdev "node-name=pflash1,driver=file,filename=${firmware_vars_path}"
			"${qemu_args[@]}"
		)
	else
		qemu_args=(-bios "$firmware_path" "${qemu_args[@]}")
	fi
fi

if (( DEBUG_MODE )); then
	qemu_args+=(
		-S
		-gdb "tcp:127.0.0.1:${DEBUG_PORT}"
		-d guest_errors,int,cpu_reset
		-D "$DEBUG_LOG_PATH"
	)
fi

if [[ -n "$QMP_SOCKET" ]]; then
	qemu_args+=( -qmp "unix:${QMP_SOCKET},server=on,wait=off" )
fi

if (( HEADLESS )); then
	qemu_args+=(-display none)
fi

if [[ "$qemu_bin" == *.exe ]]; then
	ISO_PATH="$(to_native_path "$ISO_PATH")"
	for ((i = 0; i < ${#qemu_args[@]}; i++)); do
		if [[ "${qemu_args[i]}" == "-cdrom" ]]; then
			qemu_args[i + 1]="$ISO_PATH"
			break
		fi
		if [[ "${qemu_args[i]}" == file=* ]]; then
			qemu_args[i]="file=${ISO_PATH},${qemu_args[i]#file=${BUILD_DIR}/liestra-${TARGET_ARCH}.iso,}"
		fi
	done

	if (( ${#firmware_names[@]} > 0 )); then
		firmware_path="$(to_native_path "$firmware_path")"
		if [[ "$TARGET_ARCH" == "riscv64" ]]; then
			firmware_vars_path="$(to_native_path "$firmware_vars_path")"
			qemu_args[1]="node-name=pflash0,driver=file,read-only=on,filename=${firmware_path}"
			qemu_args[3]="node-name=pflash1,driver=file,filename=${firmware_vars_path}"
		else
			qemu_args[1]="$firmware_path"
		fi
	fi

	if (( DEBUG_MODE )); then
		DEBUG_LOG_PATH="$(to_native_path "$DEBUG_LOG_PATH")"
		for ((i = 0; i < ${#qemu_args[@]}; i++)); do
			if [[ "${qemu_args[i]}" == "-D" ]]; then
				qemu_args[i + 1]="$DEBUG_LOG_PATH"
				break
			fi
		done
	fi
fi

if (( DEBUG_MODE )); then
	echo "run_qemu.sh: debug mode enabled (gdb stub on tcp:127.0.0.1:${DEBUG_PORT}, log: ${DEBUG_LOG_PATH})" >&2
fi

exec "$qemu_bin" "${qemu_args[@]}" "${EXTRA_ARGS[@]}"
