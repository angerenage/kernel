#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/cap.h>
#include <base/syscall.h>

#include <protocol/filesystem.h>
#include <protocol/vfs.h>
#include <system/capability.h>
#include <system/display.h>
#include <runtime/filesystem.h>
#include <runtime/registry.h>
#include <runtime/vfs.h>

#define VFS_PROTOCOL_VERSION_MAJOR 1u
#define VFS_PROTOCOL_VERSION_MINOR 0u

enum file_kind {
	FILE_KIND_STANDARD_INPUT,
	FILE_KIND_STANDARD_OUTPUT,
	FILE_KIND_STANDARD_ERROR,
	FILE_KIND_VFS,
};

struct libc_file {
	struct libc_file* next_open;
	enum file_kind kind;
	cap_id_t capability;
	uint64_t offset;
	size_t active_operations;
	bool readable;
	bool writable;
	bool end_of_file;
	bool error;
	bool locked;
	bool closing;
};

struct file_mode {
	bool readable;
	bool writable;
	bool create;
	bool truncate;
	bool append;
};

static FILE standard_input = {
	.kind = FILE_KIND_STANDARD_INPUT,
	.capability = CAP_ID_INVALID,
	.readable = true,
};
static FILE standard_output = {
	.kind = FILE_KIND_STANDARD_OUTPUT,
	.capability = CAP_ID_INVALID,
	.writable = true,
};
static FILE standard_error = {
	.kind = FILE_KIND_STANDARD_ERROR,
	.capability = CAP_ID_INVALID,
	.writable = true,
};

FILE* stdin = &standard_input;
FILE* stdout = &standard_output;
FILE* stderr = &standard_error;

static FILE* open_files;
static bool open_files_locked;

static void open_files_lock(void) {
	while (__atomic_test_and_set(&open_files_locked, __ATOMIC_ACQUIRE)) __asm__ volatile("" ::: "memory");
}

static void open_files_unlock(void) {
	__atomic_clear(&open_files_locked, __ATOMIC_RELEASE);
}

static bool file_is_standard(const FILE* stream) {
	return stream == &standard_input || stream == &standard_output || stream == &standard_error;
}

static void file_lock(FILE* stream) {
	while (__atomic_test_and_set(&stream->locked, __ATOMIC_ACQUIRE)) __asm__ volatile("" ::: "memory");
}

static void file_unlock(FILE* stream) {
	__atomic_clear(&stream->locked, __ATOMIC_RELEASE);
}

static bool file_operation_begin(FILE* stream) {
	FILE* current;

	if (stream == NULL) return false;
	if (file_is_standard(stream)) {
		file_lock(stream);
		return true;
	}
	open_files_lock();
	for (current = open_files; current != NULL && current != stream; current = current->next_open) {
	}
	if (current == NULL || current->closing || current->active_operations == SIZE_MAX) {
		open_files_unlock();
		return false;
	}
	current->active_operations++;
	open_files_unlock();
	file_lock(current);
	return true;
}

static void file_operation_end(FILE* stream) {
	file_unlock(stream);
	if (file_is_standard(stream)) return;
	open_files_lock();
	stream->active_operations--;
	open_files_unlock();
}

static void file_register(FILE* stream) {
	open_files_lock();
	stream->next_open = open_files;
	open_files = stream;
	open_files_unlock();
}

#ifdef RUNTIME_STDIO_TEST
size_t runtime_stdio_active_operations(FILE* stream) {
	size_t active = 0u;
	FILE* current;

	open_files_lock();
	for (current = open_files; current != NULL && current != stream; current = current->next_open) {
	}
	if (current != NULL) active = current->active_operations;
	open_files_unlock();
	return active;
}

bool runtime_stdio_is_closing(FILE* stream) {
	bool closing = false;
	FILE* current;

	open_files_lock();
	for (current = open_files; current != NULL && current != stream; current = current->next_open) {
	}
	if (current != NULL) closing = current->closing;
	open_files_unlock();
	return closing;
}
#endif

static bool call_succeeded(struct filesystem_call_result result) {
	return result.transport_status == SYSCALL_STATUS_OK && result.status == FILESYSTEM_STATUS_OK;
}

static bool file_mode_parse(const char* mode, struct file_mode* out_mode) {
	bool binary = false;
	bool update = false;
	char initial;

	if (mode == NULL || out_mode == NULL) return false;
	initial = mode[0];
	if (initial != 'r' && initial != 'w' && initial != 'a') return false;
	for (size_t index = 1u; mode[index] != '\0'; index++) {
		if (mode[index] == 'b' && !binary) binary = true;
		else if (mode[index] == '+' && !update) update = true;
		else return false;
	}
	*out_mode = (struct file_mode){
		.readable = initial == 'r' || update,
		.writable = initial != 'r' || update,
		.create = initial != 'r',
		.truncate = initial == 'w',
		.append = initial == 'a',
	};
	return true;
}

static void file_capability_drop(cap_id_t* capability) {
	if (capability == NULL || *capability == CAP_ID_INVALID) return;
	(void)cap_drop(*capability);
	*capability = CAP_ID_INVALID;
}

FILE* fopen(const char* restrict path, const char* restrict mode) {
	static const struct registry_protocol_query vfs_query = {
		.namespace_path = VFS_NAMESPACE,
		.protocol = VFS_PROTOCOL_NAME,
		.major = VFS_PROTOCOL_VERSION_MAJOR,
		.minor = VFS_PROTOCOL_VERSION_MINOR,
	};
	struct registry_service_handle vfs = {.capability = CAP_ID_INVALID};
	struct filesystem_node_handle node = {.capability = CAP_ID_INVALID};
	struct filesystem_call_result open_result;
	struct registry_call_result acquire_result;
	struct file_mode parsed_mode;
	cap_rights_t rights = 0u;
	FILE* stream = NULL;
	size_t path_size;
	cap_id_t working_directory;
	bool absolute;
	bool success = false;

	if (path == NULL || !file_mode_parse(mode, &parsed_mode)) return NULL;
	path_size = strlen(path);
	absolute = path_size != 0u && path[0] == '/';
	working_directory = filesystem_get_working_directory();
	if (absolute ? !vfs_absolute_path_valid(path, path_size)
	             : working_directory == CAP_ID_INVALID || !filesystem_relative_path_valid(path, path_size))
		return NULL;
	if (parsed_mode.readable) rights |= CAP_READ;
	if (parsed_mode.writable) rights |= CAP_WRITE;

	if (absolute) {
		acquire_result = registry_acquire(&vfs_query, VFS_SERVICE_NAME, &vfs);
		if (acquire_result.transport_status != SYSCALL_STATUS_OK || acquire_result.status != REGISTRY_STATUS_OK)
			goto cleanup;
		open_result = vfs_open(vfs.capability, path, path_size, rights, &node);
	}
	else open_result = vfs_directory_open(working_directory, path, path_size, rights, &node);
	if (!call_succeeded(open_result) && parsed_mode.create && open_result.transport_status == SYSCALL_STATUS_OK &&
			open_result.status == FILESYSTEM_STATUS_NOT_FOUND) {
		if (absolute) open_result = vfs_create_file(vfs.capability, path, path_size, rights, &node);
		else open_result = vfs_directory_create_file(working_directory, path, path_size, rights, &node);
	}
	if (!call_succeeded(open_result) || node.info.type != FILESYSTEM_NODE_FILE) goto cleanup;
	if (parsed_mode.truncate && !call_succeeded(filesystem_file_resize(node.capability, 0u))) goto cleanup;

	stream = calloc(1u, sizeof(*stream));
	if (stream == NULL) goto cleanup;
	*stream = (FILE){
		.kind = FILE_KIND_VFS,
		.capability = node.capability,
		.offset = parsed_mode.append ? node.info.size : 0u,
		.readable = parsed_mode.readable,
		.writable = parsed_mode.writable,
	};
	node.capability = CAP_ID_INVALID;
	success = true;

cleanup:
	file_capability_drop(&node.capability);
	if (vfs.capability != CAP_ID_INVALID) {
		if (cap_drop(vfs.capability) != SYSCALL_STATUS_OK) success = false;
		vfs.capability = CAP_ID_INVALID;
	}
	if (!success) {
		if (stream != NULL) {
			file_capability_drop(&stream->capability);
			free(stream);
			stream = NULL;
		}
	}
	if (stream != NULL) file_register(stream);
	return stream;
}

int fclose(FILE* stream) {
	cap_id_t capability;
	syscall_status_t status;
	FILE** cursor;

	if (stream == NULL) return EOF;
	if (file_is_standard(stream)) {
		file_lock(stream);
		stream->error = true;
		file_unlock(stream);
		return EOF;
	}
	open_files_lock();
	for (cursor = &open_files; *cursor != NULL && *cursor != stream; cursor = &(*cursor)->next_open) {
	}
	if (*cursor == NULL || stream->closing) {
		open_files_unlock();
		return EOF;
	}
	stream->closing = true;
	open_files_unlock();
	for (;;) {
		open_files_lock();
		if (stream->active_operations == 0u) {
			for (cursor = &open_files; *cursor != stream; cursor = &(*cursor)->next_open) {
			}
			*cursor = stream->next_open;
			open_files_unlock();
			break;
		}
		open_files_unlock();
		__asm__ volatile("" ::: "memory");
	}
	capability = stream->capability;
	stream->capability = CAP_ID_INVALID;
	status = cap_drop(capability);
	free(stream);
	return status == SYSCALL_STATUS_OK ? 0 : EOF;
}

static size_t file_read(FILE* stream, void* buffer, size_t size) {
	size_t transferred = 0u;

	switch (stream->kind) {
	case FILE_KIND_STANDARD_INPUT:
		if (display_read(buffer, size, &transferred) != SYSCALL_STATUS_OK) stream->error = true;
		break;
	case FILE_KIND_VFS: {
		struct filesystem_call_result result =
				filesystem_file_read(stream->capability, stream->offset, buffer, size, &transferred);
		if (!call_succeeded(result)) stream->error = true;
		break;
	}
	default:
		stream->error = true;
		break;
	}
	return transferred;
}

size_t fread(void* restrict buffer, size_t size, size_t count, FILE* restrict stream) {
	size_t total;
	size_t completed = 0u;

	if (stream == NULL) return 0u;
	if (size == 0u || count == 0u) return 0u;
	if (!file_operation_begin(stream)) return 0u;
	if (buffer == NULL || !stream->readable || count > SIZE_MAX / size) {
		stream->error = true;
		file_operation_end(stream);
		return 0u;
	}
	total = size * count;
	if (stream->kind == FILE_KIND_VFS && total > UINT64_MAX - stream->offset) {
		stream->error = true;
		file_operation_end(stream);
		return 0u;
	}
	while (completed < total && !stream->error) {
		size_t transferred = file_read(stream, (uint8_t*)buffer + completed, total - completed);

		if (transferred > total - completed) {
			stream->error = true;
			break;
		}
		if (transferred == 0u) {
			if (!stream->error) stream->end_of_file = true;
			break;
		}
		completed += transferred;
		if (stream->kind == FILE_KIND_VFS) stream->offset += transferred;
	}
	file_operation_end(stream);
	return completed / size;
}

static size_t file_write(FILE* stream, const void* buffer, size_t size) {
	size_t transferred = 0u;

	switch (stream->kind) {
	case FILE_KIND_STANDARD_OUTPUT:
		if (display_write(buffer, size) == SYSCALL_STATUS_OK) transferred = size;
		else stream->error = true;
		break;
	case FILE_KIND_STANDARD_ERROR:
		if (display_error_write(buffer, size) == SYSCALL_STATUS_OK) transferred = size;
		else stream->error = true;
		break;
	case FILE_KIND_VFS: {
		struct filesystem_call_result result =
				filesystem_file_write(stream->capability, stream->offset, buffer, size, &transferred);
		if (!call_succeeded(result)) stream->error = true;
		break;
	}
	default:
		stream->error = true;
		break;
	}
	return transferred;
}

size_t fwrite(const void* restrict buffer, size_t size, size_t count, FILE* restrict stream) {
	size_t total;
	size_t completed = 0u;

	if (stream == NULL) return 0u;
	if (size == 0u || count == 0u) return 0u;
	if (!file_operation_begin(stream)) return 0u;
	if (buffer == NULL || !stream->writable || count > SIZE_MAX / size) {
		stream->error = true;
		file_operation_end(stream);
		return 0u;
	}
	total = size * count;
	if (stream->kind == FILE_KIND_VFS && total > UINT64_MAX - stream->offset) {
		stream->error = true;
		file_operation_end(stream);
		return 0u;
	}
	while (completed < total && !stream->error) {
		size_t transferred = file_write(stream, (const uint8_t*)buffer + completed, total - completed);

		if (transferred == 0u || transferred > total - completed) {
			stream->error = true;
			break;
		}
		completed += transferred;
		if (stream->kind == FILE_KIND_VFS) stream->offset += transferred;
	}
	file_operation_end(stream);
	return completed / size;
}

int feof(FILE* stream) {
	bool result;

	if (!file_operation_begin(stream)) return 0;
	result = stream->end_of_file;
	file_operation_end(stream);
	return result ? 1 : 0;
}

int ferror(FILE* stream) {
	bool result;

	if (!file_operation_begin(stream)) return 1;
	result = stream->error;
	file_operation_end(stream);
	return result ? 1 : 0;
}

void clearerr(FILE* stream) {
	if (!file_operation_begin(stream)) return;
	stream->end_of_file = false;
	stream->error = false;
	file_operation_end(stream);
}

static bool seek_offset(uint64_t base, long offset, uint64_t* result) {
	if (offset >= 0) {
		if ((uint64_t)offset > UINT64_MAX - base) return false;
		*result = base + (uint64_t)offset;
		return true;
	}
	uint64_t magnitude = (uint64_t)(-(offset + 1l)) + 1u;
	if (magnitude > base) return false;
	*result = base - magnitude;
	return true;
}

int fseek(FILE* stream, long offset, int origin) {
	struct filesystem_node_info info;
	uint64_t base;
	uint64_t position;

	if (!file_operation_begin(stream)) return EOF;
	if (stream->kind != FILE_KIND_VFS || stream->capability == CAP_ID_INVALID) goto error;
	switch (origin) {
	case SEEK_SET:
		base = 0u;
		break;
	case SEEK_CUR:
		base = stream->offset;
		break;
	case SEEK_END:
		if (!call_succeeded(filesystem_file_info(stream->capability, &info))) goto error;
		base = info.size;
		break;
	default:
		goto error;
	}
	if (!seek_offset(base, offset, &position)) goto error;
	stream->offset = position;
	stream->end_of_file = false;
	file_operation_end(stream);
	return 0;

error:
	stream->error = true;
	file_operation_end(stream);
	return EOF;
}

long ftell(FILE* stream) {
	long result;

	if (!file_operation_begin(stream)) return -1l;
	if (stream->kind != FILE_KIND_VFS || stream->capability == CAP_ID_INVALID || stream->offset > LONG_MAX) {
		stream->error = true;
		result = -1l;
	}
	else {
		result = (long)stream->offset;
	}
	file_operation_end(stream);
	return result;
}

int fflush(FILE* stream) {
	if (stream == NULL) return 0;
	if (!file_operation_begin(stream)) return EOF;
	if (!stream->writable || (stream->kind == FILE_KIND_VFS && stream->capability == CAP_ID_INVALID)) {
		stream->error = true;
		file_operation_end(stream);
		return EOF;
	}
	file_operation_end(stream);
	return 0;
}
