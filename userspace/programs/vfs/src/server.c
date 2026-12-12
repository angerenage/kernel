#include "server.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/cap.h>
#include <base/process.h>

#include <protocol/vfs.h>
#include <system/capability.h>
#include <system/channel.h>
#include <system/process.h>
#include <system/signal.h>
#include <system/trace.h>
#include <runtime/filesystem.h>
#include <runtime/registry.h>
#include <runtime/vfs.h>

#define VFS_SERVICE_OBJECT_ID 1u
#define VFS_PROTOCOL_VERSION_MAJOR 1u
#define VFS_PROTOCOL_VERSION_MINOR 0u
#define VFS_SERVICE_CLIENT_RIGHTS ((cap_rights_t)(CAP_CALL | CAP_READ | CAP_WRITE | CAP_MANAGE | CAP_DELEGATE))

TRACE_LABEL(trace_directory_enumerate, "vfs/directory/enumerate");

struct vfs_mount {
	uint64_t id;
	char* path;
	size_t path_size;
	cap_id_t root_cap;
	struct filesystem_node_info root_info;
	uint32_t flags;
	bool read_only;
	bool synthetic;
	struct vfs_mount* next;
};

struct vfs_directory {
	char* path;
	size_t path_size;
	cap_id_t raw_cap;
	uint64_t mount_id;
	bool read_only;
	bool attached;
	struct vfs_directory* next;
};

struct rename_update {
	struct vfs_directory* directory;
	char* path;
	size_t path_size;
	struct rename_update* next;
};

static channel_id_t vfs_endpoint = CHANNEL_ID_INVALID;
static cap_id_t vfs_activity = CAP_ID_INVALID;
static cap_id_t vfs_service_cap = CAP_ID_INVALID;
static process_id_t vfs_pid = PROCESS_PID_INVALID;
static struct vfs_mount* mounts;
static struct vfs_directory* directories;
static uint64_t next_mount_id = 1u;
static uint8_t request_buffer[CAP_MAX_REQUEST_SIZE];

static bool reply_request(cap_call_id_t call_id, const void* response, size_t response_size, syscall_status_t status) {
	return channel_reply(call_id, response, response_size, status) == SYSCALL_STATUS_OK;
}

static bool reply_transport(const struct cap_request* call, syscall_status_t status) {
	return reply_request(call->call_id, NULL, 0u, status);
}

static bool reply_domain(const struct cap_request* call, enum filesystem_status status) {
	const struct filesystem_response_header response = {
		.status = status,
		.reserved = 0u,
	};
	return reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK);
}

static bool reply_call_failure(const struct cap_request* call, struct filesystem_call_result result) {
	if (result.transport_status != SYSCALL_STATUS_OK) return reply_transport(call, result.transport_status);
	return reply_domain(call, result.status);
}

static bool copy_request(const struct cap_request* call, const void* data, void* out, size_t size) {
	if (call == NULL || data == NULL || out == NULL || call->request_size < size) return false;
	memcpy(out, data, size);
	return true;
}

static bool request_has_rights(const struct cap_request* call, cap_rights_t rights) {
	return (call->rights & rights) == rights;
}

static bool node_rights_valid(cap_rights_t rights) {
	return (rights & ~FILESYSTEM_NODE_REQUEST_RIGHTS) == 0u;
}

static bool absolute_path_valid(const void* path, size_t path_size) {
	const uint8_t* bytes = path;

	if (path == NULL || path_size == 0u || bytes[0] != '/') return false;
	return path_size == 1u || filesystem_relative_path_valid(bytes + 1u, path_size - 1u);
}

static char* path_copy(const void* path, size_t path_size) {
	char* copy = malloc(path_size);
	if (copy != NULL) memcpy(copy, path, path_size);
	return copy;
}

static bool path_equal(const char* left, size_t left_size, const char* right, size_t right_size) {
	return left_size == right_size && memcmp(left, right, left_size) == 0;
}

static bool path_contains(const char* parent, size_t parent_size, const char* path, size_t path_size) {
	if (parent_size == 1u && parent[0] == '/') return path_size != 0u && path[0] == '/';
	if (path_size < parent_size || memcmp(parent, path, parent_size) != 0) return false;
	return path_size == parent_size || path[parent_size] == '/';
}

static uint64_t directory_object_id(const struct vfs_directory* directory) {
	return (uint64_t)(uintptr_t)directory;
}

static struct vfs_directory* find_directory(uint64_t object_id) {
	for (struct vfs_directory* directory = directories; directory != NULL; directory = directory->next) {
		if (directory_object_id(directory) == object_id) return directory;
	}
	return NULL;
}

static void unlink_directory(struct vfs_directory* target) {
	struct vfs_directory** cursor = &directories;
	while (*cursor != NULL) {
		if (*cursor == target) {
			*cursor = target->next;
			target->next = NULL;
			return;
		}
		cursor = &(*cursor)->next;
	}
}

static void release_directory(struct vfs_directory* directory) {
	if (directory == NULL) return;
	if (directory->raw_cap != CAP_ID_INVALID) (void)cap_drop(directory->raw_cap);
	free(directory->path);
	free(directory);
}

static struct vfs_mount* find_exact_mount(const char* path, size_t path_size) {
	for (struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		if (path_equal(mount->path, mount->path_size, path, path_size)) return mount;
	}
	return NULL;
}

static struct vfs_mount* find_mount_by_id(uint64_t id) {
	for (struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		if (mount->id == id) return mount;
	}
	return NULL;
}

static struct vfs_mount* find_mount(const char* path, size_t path_size) {
	for (struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		if (path_contains(mount->path, mount->path_size, path, path_size)) return mount;
	}
	return NULL;
}

static bool mount_at_or_below(const char* path, size_t path_size) {
	for (const struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		if (path_contains(path, path_size, mount->path, mount->path_size)) return true;
	}
	return false;
}

static bool mount_has_children(const struct vfs_mount* target) {
	for (const struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		if (mount != target && mount->path_size > target->path_size &&
				path_contains(target->path, target->path_size, mount->path, mount->path_size))
			return true;
	}
	return false;
}

static void insert_mount(struct vfs_mount* mount) {
	struct vfs_mount** cursor = &mounts;
	while (*cursor != NULL && (*cursor)->path_size >= mount->path_size) cursor = &(*cursor)->next;
	mount->next = *cursor;
	*cursor = mount;
}

static void unlink_mount(struct vfs_mount* target) {
	struct vfs_mount** cursor = &mounts;
	while (*cursor != NULL) {
		if (*cursor == target) {
			*cursor = target->next;
			target->next = NULL;
			return;
		}
		cursor = &(*cursor)->next;
	}
}

static void relative_path(
		const struct vfs_mount* mount, const char* path, size_t path_size, const void** out_path, size_t* out_size) {
	if (path_size == mount->path_size) {
		*out_path = NULL;
		*out_size = 0u;
		return;
	}
	if (mount->path_size == 1u) {
		*out_path = path + 1u;
		*out_size = path_size - 1u;
		return;
	}
	*out_path = path + mount->path_size + 1u;
	*out_size = path_size - mount->path_size - 1u;
}

static void apply_mount_flags(const char* path, size_t path_size, bool read_only, struct filesystem_node_info* info) {
	const struct vfs_mount* exact = find_exact_mount(path, path_size);
	if (read_only || (exact != NULL && exact->read_only)) info->flags |= FILESYSTEM_NODE_READ_ONLY;
	if (exact != NULL) info->flags |= FILESYSTEM_NODE_MOUNT_POINT;
}

static bool mount_child_name(
		const struct vfs_mount* mount, const struct vfs_directory* directory, const char** out_name, size_t* out_size) {
	const char* name;
	size_t name_size;

	if (directory->path_size == 1u) {
		if (mount->path_size <= 1u) return false;
		name = mount->path + 1u;
		name_size = mount->path_size - 1u;
	}
	else {
		if (mount->path_size <= directory->path_size + 1u ||
				memcmp(mount->path, directory->path, directory->path_size) != 0 ||
				mount->path[directory->path_size] != '/')
			return false;
		name = mount->path + directory->path_size + 1u;
		name_size = mount->path_size - directory->path_size - 1u;
	}
	if (memchr(name, '/', name_size) != NULL) return false;
	*out_name = name;
	*out_size = name_size;
	return true;
}

static void patch_enumeration(
		struct vfs_directory* directory, struct filesystem_directory_entry* entries, size_t count) {
	if (!directory->attached) return;
	for (struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		const char* name;
		size_t name_size;
		if (!mount_child_name(mount, directory, &name, &name_size)) continue;
		for (size_t i = 0u; i < count; i++) {
			if (entries[i].name_size != name_size || memcmp(entries[i].name, name, name_size) != 0) continue;
			entries[i].info = mount->root_info;
			entries[i].info.flags |= FILESYSTEM_NODE_MOUNT_POINT;
			if (mount->read_only) entries[i].info.flags |= FILESYSTEM_NODE_READ_ONLY;
			break;
		}
	}
}

static bool reply_open_directory(const struct cap_request* call, const char* path, size_t path_size, cap_id_t raw_cap,
		uint64_t mount_id, bool read_only, cap_rights_t rights, struct filesystem_node_info info,
		bool* out_transferred) {
	struct vfs_directory* directory;
	struct filesystem_open_response response;
	cap_id_t published_cap = CAP_ID_INVALID;
	syscall_status_t status;
	if (out_transferred != NULL) *out_transferred = false;

	directory = calloc(1u, sizeof(*directory));
	if (directory == NULL) {
		if (raw_cap != CAP_ID_INVALID) (void)cap_drop(raw_cap);
		return reply_transport(call, SYSCALL_STATUS_FAILED);
	}
	directory->path = path_copy(path, path_size);
	if (directory->path == NULL) {
		if (raw_cap != CAP_ID_INVALID) (void)cap_drop(raw_cap);
		free(directory);
		return reply_transport(call, SYSCALL_STATUS_FAILED);
	}
	directory->path_size = path_size;
	directory->raw_cap = raw_cap;
	directory->mount_id = mount_id;
	directory->read_only = read_only;
	directory->attached = true;
	if (directory_object_id(directory) == 0u || directory_object_id(directory) == VFS_SERVICE_OBJECT_ID) {
		release_directory(directory);
		return reply_transport(call, SYSCALL_STATUS_FAILED);
	}
	status = cap_publish(vfs_endpoint,
			directory_object_id(directory),
			call->caller,
			CAP_CALL | rights,
			CAP_ID_INVALID,
			&published_cap);
	if (status != SYSCALL_STATUS_OK) {
		release_directory(directory);
		return reply_transport(call, status);
	}
	directory->next = directories;
	directories = directory;
	response = (struct filesystem_open_response){
		.header = {.status = FILESYSTEM_STATUS_OK, .reserved = 0u},
		.info = info,
		.capability = published_cap,
	};
	if (reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK)) {
		if (out_transferred != NULL) *out_transferred = true;
		return true;
	}
	(void)cap_unpublish(vfs_endpoint, directory_object_id(directory));
	unlink_directory(directory);
	release_directory(directory);
	return false;
}

static bool reply_open_file(const struct cap_request* call, cap_id_t raw_cap, cap_rights_t rights,
		struct filesystem_node_info info, bool* out_transferred) {
	struct filesystem_open_response response;
	cap_id_t delegated = CAP_ID_INVALID;
	syscall_status_t status;
	if (out_transferred != NULL) *out_transferred = false;

	status = cap_delegate(raw_cap, call->caller, CAP_CALL | rights, &delegated);
	if (status == SYSCALL_STATUS_OK) {
		syscall_status_t drop_status = cap_drop(raw_cap);
		if (drop_status != SYSCALL_STATUS_OK) status = drop_status;
	}
	else {
		(void)cap_drop(raw_cap);
	}
	if (status != SYSCALL_STATUS_OK) {
		if (delegated != CAP_ID_INVALID) (void)cap_revoke(delegated, 0u);
		return reply_transport(call, status);
	}
	response = (struct filesystem_open_response){
		.header = {.status = FILESYSTEM_STATUS_OK, .reserved = 0u},
		.info = info,
		.capability = delegated,
	};
	if (reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK)) {
		if (out_transferred != NULL) *out_transferred = true;
		return true;
	}
	(void)cap_revoke(delegated, 0u);
	return false;
}

static bool reply_open_node(const struct cap_request* call, const char* path, size_t path_size, cap_rights_t rights,
		struct filesystem_node_handle* node, struct vfs_mount* mount, bool* out_transferred) {
	bool read_only = mount->read_only || (node->info.flags & FILESYSTEM_NODE_READ_ONLY) != 0u;
	apply_mount_flags(path, path_size, read_only, &node->info);
	if (node->info.type == FILESYSTEM_NODE_FILE)
		return reply_open_file(call, node->capability, rights, node->info, out_transferred);
	return reply_open_directory(
			call, path, path_size, node->capability, mount->id, read_only, rights, node->info, out_transferred);
}

static struct filesystem_call_result open_raw_node(struct vfs_mount* mount, const char* path, size_t path_size,
		cap_rights_t rights, struct filesystem_node_handle* out_node) {
	const void* relative;
	size_t relative_size;
	syscall_status_t status;

	*out_node = (struct filesystem_node_handle){.capability = CAP_ID_INVALID};
	relative_path(mount, path, path_size, &relative, &relative_size);
	if (relative_size != 0u) {
		return filesystem_directory_open(
				mount->root_cap, relative, relative_size, rights | CAP_READ | CAP_DELEGATE, out_node);
	}
	out_node->info = mount->root_info;
	status = cap_delegate(mount->root_cap, vfs_pid, CAP_CALL | CAP_READ | (rights & CAP_WRITE), &out_node->capability);
	return (struct filesystem_call_result){
		.status = status == SYSCALL_STATUS_OK ? FILESYSTEM_STATUS_OK : FILESYSTEM_STATUS_NONE,
		.transport_status = status,
	};
}

static bool open_path(const struct cap_request* call, const char* path, size_t path_size, cap_rights_t rights) {
	struct vfs_mount* mount;
	struct filesystem_node_handle node;
	struct filesystem_call_result result;

	mount = find_mount(path, path_size);
	if (mount == NULL) {
		struct filesystem_node_info info = {
			.type = FILESYSTEM_NODE_DIRECTORY,
			.flags = FILESYSTEM_NODE_READ_ONLY,
			.size = 0u,
		};
		if (path_size != 1u) return reply_domain(call, FILESYSTEM_STATUS_NOT_FOUND);
		return reply_open_directory(call, path, path_size, CAP_ID_INVALID, 0u, true, rights, info, NULL);
	}
	if (mount->read_only && (rights & CAP_WRITE) != 0u) return reply_domain(call, FILESYSTEM_STATUS_READ_ONLY);
	result = open_raw_node(mount, path, path_size, rights, &node);
	if (result.transport_status != SYSCALL_STATUS_OK) return reply_call_failure(call, result);
	if (result.status != FILESYSTEM_STATUS_OK) return reply_call_failure(call, result);
	return reply_open_node(call, path, path_size, rights, &node, mount, NULL);
}

static bool handle_open(const struct cap_request* call, const void* data) {
	struct vfs_open_request request;
	const char* path;
	size_t expected_size;

	if (!request_has_rights(call, CAP_CALL | CAP_READ)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_open_response) || !node_rights_valid(request.rights))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if ((request.rights & ~call->rights) != 0u) return reply_transport(call, SYSCALL_STATUS_DENIED);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return open_path(call, path, request.path_size, request.rights);
}

static bool create_path(const struct cap_request* call, const char* path, size_t path_size, cap_rights_t rights,
		uint32_t expected_type) {
	struct vfs_mount* mount;
	struct filesystem_node_handle node = {.capability = CAP_ID_INVALID};
	struct filesystem_call_result result;
	const void* relative;
	size_t relative_size;
	cap_rights_t raw_rights;

	if (path_size == 1u || find_exact_mount(path, path_size) != NULL)
		return reply_domain(call, FILESYSTEM_STATUS_ALREADY_EXISTS);
	mount = find_mount(path, path_size);
	if (mount == NULL || mount->read_only) return reply_domain(call, FILESYSTEM_STATUS_READ_ONLY);
	relative_path(mount, path, path_size, &relative, &relative_size);
	if (relative_size == 0u) return reply_domain(call, FILESYSTEM_STATUS_ALREADY_EXISTS);
	raw_rights = expected_type == FILESYSTEM_NODE_FILE ? rights | CAP_DELEGATE : CAP_READ | (rights & CAP_WRITE);
	if (expected_type == FILESYSTEM_NODE_FILE) {
		result = filesystem_directory_create_file(mount->root_cap, relative, relative_size, raw_rights, &node);
	}
	else {
		result = filesystem_directory_create_directory(mount->root_cap, relative, relative_size, raw_rights, &node);
	}
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
		return reply_call_failure(call, result);
	bool transferred = false;
	bool replied = reply_open_node(call, path, path_size, rights, &node, mount, &transferred);
	if (!transferred) {
		struct filesystem_call_result rollback = filesystem_directory_remove(mount->root_cap, relative, relative_size);
		if (rollback.transport_status != SYSCALL_STATUS_OK || rollback.status != FILESYSTEM_STATUS_OK)
			printf("vfs: failed to roll back creation at %.*s: transport=%u status=%u\n",
					(int)path_size,
					path,
					(unsigned)rollback.transport_status,
					(unsigned)rollback.status);
	}
	return replied;
}

static bool handle_create(const struct cap_request* call, const void* data, uint32_t expected_type) {
	struct vfs_open_request request;
	const char* path;
	size_t expected_size;

	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_open_response) || !node_rights_valid(request.rights))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if ((request.rights & ~call->rights) != 0u) return reply_transport(call, SYSCALL_STATUS_DENIED);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return create_path(call, path, request.path_size, request.rights, expected_type);
}

static void detach_directories(uint64_t mount_id, const char* path, size_t path_size) {
	for (struct vfs_directory* directory = directories; directory != NULL; directory = directory->next) {
		if (directory->attached && directory->mount_id == mount_id &&
				path_contains(path, path_size, directory->path, directory->path_size))
			directory->attached = false;
	}
}

static bool remove_path(const struct cap_request* call, const char* path, size_t path_size, bool deferred) {
	struct vfs_mount* mount;
	struct filesystem_call_result result;
	const void* relative;
	size_t relative_size;

	if (path_size == 1u || mount_at_or_below(path, path_size)) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	mount = find_mount(path, path_size);
	if (mount == NULL || mount->read_only) return reply_domain(call, FILESYSTEM_STATUS_READ_ONLY);
	relative_path(mount, path, path_size, &relative, &relative_size);
	result = deferred ? filesystem_directory_remove_deferred(mount->root_cap, relative, relative_size)
	                  : filesystem_directory_remove(mount->root_cap, relative, relative_size);
	if (deferred && result.transport_status == SYSCALL_STATUS_BAD_ARGUMENT)
		return reply_domain(call, FILESYSTEM_STATUS_UNSUPPORTED);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
		return reply_call_failure(call, result);
	detach_directories(mount->id, path, path_size);
	return reply_domain(call, FILESYSTEM_STATUS_OK);
}

static bool handle_remove(const struct cap_request* call, const void* data) {
	struct vfs_path_request request;
	const char* path;
	size_t expected_size;

	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return remove_path(call, path, request.path_size, false);
}

static void free_rename_updates(struct rename_update* updates) {
	while (updates != NULL) {
		struct rename_update* next = updates->next;
		free(updates->path);
		free(updates);
		updates = next;
	}
}

static struct rename_update* prepare_rename_updates(
		uint64_t mount_id, const char* old_path, size_t old_path_size, const char* new_path, size_t new_path_size) {
	struct rename_update* updates = NULL;

	for (struct vfs_directory* directory = directories; directory != NULL; directory = directory->next) {
		struct rename_update* update;
		size_t suffix_size;
		size_t replacement_size;
		if (!directory->attached || directory->mount_id != mount_id ||
				!path_contains(old_path, old_path_size, directory->path, directory->path_size))
			continue;
		suffix_size = directory->path_size - old_path_size;
		if (new_path_size > SIZE_MAX - suffix_size) {
			free_rename_updates(updates);
			return NULL;
		}
		replacement_size = new_path_size + suffix_size;
		update = calloc(1u, sizeof(*update));
		if (update != NULL) update->path = malloc(replacement_size);
		if (update == NULL || update->path == NULL) {
			if (update != NULL) free(update);
			free_rename_updates(updates);
			return NULL;
		}
		memcpy(update->path, new_path, new_path_size);
		memcpy(update->path + new_path_size, directory->path + old_path_size, suffix_size);
		update->directory = directory;
		update->path_size = replacement_size;
		update->next = updates;
		updates = update;
	}
	return updates;
}

static void apply_rename_updates(struct rename_update* updates) {
	while (updates != NULL) {
		struct rename_update* next = updates->next;
		free(updates->directory->path);
		updates->directory->path = updates->path;
		updates->directory->path_size = updates->path_size;
		free(updates);
		updates = next;
	}
}

static bool rename_path(const struct cap_request* call, const char* old_path, size_t old_path_size,
		const char* new_path, size_t new_path_size) {
	struct vfs_mount* old_mount;
	struct vfs_mount* new_mount;
	struct filesystem_call_result result;
	struct rename_update* updates;
	const void* old_relative;
	const void* new_relative;
	size_t old_relative_size;
	size_t new_relative_size;

	if (old_path_size == 1u || new_path_size == 1u || mount_at_or_below(old_path, old_path_size) ||
			mount_at_or_below(new_path, new_path_size))
		return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	old_mount = find_mount(old_path, old_path_size);
	new_mount = find_mount(new_path, new_path_size);
	if (old_mount != new_mount) return reply_domain(call, FILESYSTEM_STATUS_CROSS_FILESYSTEM);
	if (old_mount == NULL || old_mount->read_only) return reply_domain(call, FILESYSTEM_STATUS_READ_ONLY);
	relative_path(old_mount, old_path, old_path_size, &old_relative, &old_relative_size);
	relative_path(new_mount, new_path, new_path_size, &new_relative, &new_relative_size);
	updates = prepare_rename_updates(old_mount->id, old_path, old_path_size, new_path, new_path_size);
	if (updates == NULL) {
		bool needs_update = false;
		for (struct vfs_directory* directory = directories; directory != NULL; directory = directory->next) {
			if (directory->attached && directory->mount_id == old_mount->id &&
					path_contains(old_path, old_path_size, directory->path, directory->path_size)) {
				needs_update = true;
				break;
			}
		}
		if (needs_update) return reply_transport(call, SYSCALL_STATUS_FAILED);
	}
	result = filesystem_directory_rename(
			old_mount->root_cap, old_relative, old_relative_size, new_relative, new_relative_size);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK) {
		free_rename_updates(updates);
		return reply_call_failure(call, result);
	}
	apply_rename_updates(updates);
	return reply_domain(call, FILESYSTEM_STATUS_OK);
}

static bool handle_rename(const struct cap_request* call, const void* data) {
	struct vfs_rename_request request;
	const char* old_path;
	const char* new_path;
	size_t expected_size;

	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.reserved != 0u || request.old_path_size == 0u ||
			request.new_path_size == 0u || request.old_path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			request.new_path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) - request.old_path_size ||
			(expected_size = sizeof(request) + request.old_path_size + request.new_path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	old_path = (const char*)data + sizeof(request);
	new_path = old_path + request.old_path_size;
	if (!absolute_path_valid(old_path, request.old_path_size) || !absolute_path_valid(new_path, request.new_path_size))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return rename_path(call, old_path, request.old_path_size, new_path, request.new_path_size);
}

static syscall_status_t resolve_directory_path(const struct vfs_directory* directory, const void* relative,
		size_t relative_size, char** out_path, size_t* out_size) {
	size_t separator_size;
	size_t path_size;
	char* path;

	if (directory == NULL || relative == NULL || relative_size == 0u || out_path == NULL || out_size == NULL)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	*out_path = NULL;
	*out_size = 0u;
	separator_size = directory->path_size == 1u ? 0u : 1u;
	if (directory->path_size > SIZE_MAX - separator_size ||
			relative_size > SIZE_MAX - directory->path_size - separator_size)
		return SYSCALL_STATUS_BAD_ARGUMENT;
	size_t capacity = directory->path_size + separator_size + relative_size;
	path = malloc(capacity);
	if (path == NULL) return SYSCALL_STATUS_FAILED;
	if (!vfs_resolve_directory_path(
				directory->path, directory->path_size, relative, relative_size, path, capacity, &path_size)) {
		free(path);
		return SYSCALL_STATUS_BAD_ARGUMENT;
	}
	*out_path = path;
	*out_size = path_size;
	return SYSCALL_STATUS_OK;
}

static bool handle_directory_open_path(
		const struct cap_request* call, struct vfs_directory* directory, const void* data, uint32_t expected_type) {
	struct filesystem_directory_open_request request;
	const void* relative;
	char* path = NULL;
	size_t expected_size;
	size_t path_size;
	syscall_status_t status;
	bool replied;

	if (!request_has_rights(call, CAP_CALL | (expected_type == FILESYSTEM_NODE_INVALID ? CAP_READ : CAP_WRITE)))
		return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_open_response) || !node_rights_valid(request.rights))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if ((request.rights & ~call->rights) != 0u) return reply_transport(call, SYSCALL_STATUS_DENIED);
	relative = (const uint8_t*)data + sizeof(request);
	if (!vfs_relative_path_valid(relative, request.path_size))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (!directory->attached) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	status = resolve_directory_path(directory, relative, request.path_size, &path, &path_size);
	if (status != SYSCALL_STATUS_OK) return reply_transport(call, status);
	if (expected_type == FILESYSTEM_NODE_INVALID) replied = open_path(call, path, path_size, request.rights);
	else replied = create_path(call, path, path_size, request.rights, expected_type);
	free(path);
	return replied;
}

static bool handle_directory_remove(
		const struct cap_request* call, struct vfs_directory* directory, const void* data, bool deferred) {
	struct filesystem_directory_path_request request;
	const void* relative;
	char* path = NULL;
	size_t expected_size;
	size_t path_size;
	syscall_status_t status;
	bool replied;

	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	relative = (const uint8_t*)data + sizeof(request);
	if (!vfs_relative_path_valid(relative, request.path_size))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (!directory->attached) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	status = resolve_directory_path(directory, relative, request.path_size, &path, &path_size);
	if (status != SYSCALL_STATUS_OK) return reply_transport(call, status);
	replied = remove_path(call, path, path_size, deferred);
	free(path);
	return replied;
}

static bool handle_directory_sync(const struct cap_request* call, struct vfs_directory* directory, const void* data) {
	struct filesystem_info_request request;
	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || call->request_size != sizeof(request) ||
			request.reserved != 0u || call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (!directory->attached) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	struct filesystem_call_result result = filesystem_directory_sync(directory->raw_cap);
	return result.transport_status == SYSCALL_STATUS_OK ? reply_domain(call, result.status)
	                                                    : reply_transport(call, result.transport_status);
}

static bool handle_directory_rename(const struct cap_request* call, struct vfs_directory* directory, const void* data) {
	struct filesystem_directory_rename_request request;
	const void* old_relative;
	const void* new_relative;
	char* old_path = NULL;
	char* new_path = NULL;
	size_t expected_size;
	size_t old_path_size;
	size_t new_path_size;
	syscall_status_t status;
	bool replied;

	if (!request_has_rights(call, CAP_CALL | CAP_WRITE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.reserved != 0u || request.old_path_size == 0u ||
			request.new_path_size == 0u || request.old_path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			request.new_path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) - request.old_path_size ||
			(expected_size = sizeof(request) + request.old_path_size + request.new_path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	old_relative = (const uint8_t*)data + sizeof(request);
	new_relative = (const uint8_t*)old_relative + request.old_path_size;
	if (!vfs_relative_path_valid(old_relative, request.old_path_size) ||
			!vfs_relative_path_valid(new_relative, request.new_path_size))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (!directory->attached) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	status = resolve_directory_path(directory, old_relative, request.old_path_size, &old_path, &old_path_size);
	if (status == SYSCALL_STATUS_OK)
		status = resolve_directory_path(directory, new_relative, request.new_path_size, &new_path, &new_path_size);
	if (status != SYSCALL_STATUS_OK) {
		free(old_path);
		return reply_transport(call, status);
	}
	replied = rename_path(call, old_path, old_path_size, new_path, new_path_size);
	free(new_path);
	free(old_path);
	return replied;
}

static bool handle_directory_info(const struct cap_request* call, struct vfs_directory* directory, const void* data) {
	struct filesystem_info_request request;
	struct filesystem_info_response response;
	struct filesystem_call_result result;

	if (!request_has_rights(call, CAP_CALL | CAP_READ)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || call->request_size != sizeof(request) ||
			request.reserved != 0u || call->response_capacity < sizeof(response))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (directory->raw_cap == CAP_ID_INVALID) {
		response.info = (struct filesystem_node_info){
			.type = FILESYSTEM_NODE_DIRECTORY,
			.flags = FILESYSTEM_NODE_READ_ONLY,
			.size = 0u,
		};
	}
	else {
		result = filesystem_directory_info(directory->raw_cap, &response.info);
		if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
			return reply_call_failure(call, result);
	}
	if (directory->attached)
		apply_mount_flags(directory->path, directory->path_size, directory->read_only, &response.info);
	else if (directory->read_only) response.info.flags |= FILESYSTEM_NODE_READ_ONLY;
	response.header = (struct filesystem_response_header){.status = FILESYSTEM_STATUS_OK, .reserved = 0u};
	return reply_request(call->call_id, &response, sizeof(response), SYSCALL_STATUS_OK);
}

static bool synthetic_mount_needs_entry(
		struct vfs_mount* mount, struct vfs_directory* directory, const char** out_name, size_t* out_name_size) {
	struct filesystem_node_handle raw_node = {.capability = CAP_ID_INVALID};
	if (!mount->synthetic || !directory->attached || !mount_child_name(mount, directory, out_name, out_name_size))
		return false;
	struct vfs_mount* backing = find_mount_by_id(directory->mount_id);
	if (backing == NULL) return true;
	struct filesystem_call_result result = open_raw_node(backing, mount->path, mount->path_size, CAP_READ, &raw_node);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK) return true;
	if (raw_node.capability != CAP_ID_INVALID) (void)cap_drop(raw_node.capability);
	return false;
}

static bool handle_directory_enumerate(
		const struct cap_request* call, struct vfs_directory* directory, const void* data) {
	struct filesystem_directory_enumerate_request request;
	struct filesystem_directory_enumerate_response* response;
	struct filesystem_call_result result;
	size_t capacity;
	size_t maximum_count;
	size_t returned = 0u;
	uint64_t total = 0u;
	TRACE_SCOPE(trace, &trace_directory_enumerate);

	if (!request_has_rights(call, CAP_CALL | CAP_READ)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	maximum_count = (CAP_MAX_RESPONSE_SIZE - sizeof(*response)) / sizeof(struct filesystem_directory_entry);
	if (!copy_request(call, data, &request, sizeof(request)) || call->request_size != sizeof(request) ||
			request.reserved != 0u || call->response_capacity < sizeof(*response))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (request.count > maximum_count ||
			request.count > (call->response_capacity - sizeof(*response)) / sizeof(struct filesystem_directory_entry))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	capacity = sizeof(*response) + (size_t)request.count * sizeof(struct filesystem_directory_entry);
	response = malloc(capacity);
	if (response == NULL) return reply_transport(call, SYSCALL_STATUS_FAILED);
	uint64_t raw_total = 0u;
	if (directory->raw_cap != CAP_ID_INVALID) {
		if (request.count != 0u)
			result = filesystem_directory_enumerate(directory->raw_cap,
					request.offset,
					response->entries,
					(size_t)request.count,
					&returned,
					&raw_total);
		else {
			size_t ignored;
			result = filesystem_directory_enumerate(directory->raw_cap, 0u, NULL, 0u, &ignored, &raw_total);
		}
		if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK) {
			free(response);
			return reply_call_failure(call, result);
		}
	}
	patch_enumeration(directory, response->entries, returned);
	uint64_t synthetic_count = 0u;
	for (struct vfs_mount* mount = mounts; mount != NULL; mount = mount->next) {
		const char* name;
		size_t name_size;
		if (synthetic_mount_needs_entry(mount, directory, &name, &name_size)) synthetic_count++;
	}
	total = raw_total + synthetic_count;
	uint64_t synthetic_offset = request.offset > raw_total ? request.offset - raw_total : 0u;
	if (request.offset >= raw_total || returned >= raw_total - request.offset) {
		uint64_t index = 0u;
		for (struct vfs_mount* mount = mounts; mount != NULL && returned < request.count; mount = mount->next) {
			const char* name;
			size_t name_size;
			if (!synthetic_mount_needs_entry(mount, directory, &name, &name_size)) continue;
			if (index++ < synthetic_offset) continue;
			struct filesystem_directory_entry* entry = &response->entries[returned++];
			*entry = (struct filesystem_directory_entry){
				.name_size = (uint32_t)name_size,
				.info = mount->root_info,
			};
			entry->info.flags |= FILESYSTEM_NODE_MOUNT_POINT;
			if (mount->read_only) entry->info.flags |= FILESYSTEM_NODE_READ_ONLY;
			memcpy(entry->name, name, name_size);
		}
	}
	response->header = (struct filesystem_response_header){.status = FILESYSTEM_STATUS_OK, .reserved = 0u};
	response->total = total;
	response->returned = returned;
	bool replied = reply_request(call->call_id,
			response,
			sizeof(*response) + returned * sizeof(struct filesystem_directory_entry),
			SYSCALL_STATUS_OK);
	free(response);
	return replied;
}

static uint64_t allocate_mount_id(void) {
	for (;;) {
		uint64_t id = next_mount_id++;
		if (id != 0u && find_mount_by_id(id) == NULL) return id;
	}
}

static void free_mount_record(struct vfs_mount* mount) {
	if (mount == NULL) return;
	free(mount->path);
	free(mount);
}

static void detach_mount_directories(uint64_t mount_id) {
	for (struct vfs_directory* item = directories; item != NULL; item = item->next) {
		if (item->mount_id == mount_id) item->attached = false;
	}
}

static struct filesystem_call_result prepare_mount(const char* path, size_t path_size, cap_id_t root_capability,
		uint32_t flags, bool synthetic, struct vfs_mount** out_mount) {
	struct filesystem_node_info info;
	struct filesystem_call_result result = filesystem_directory_info(root_capability, &info);
	cap_id_t probe = CAP_ID_INVALID;
	*out_mount = NULL;
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK) return result;
	if (info.type != FILESYSTEM_NODE_DIRECTORY)
		return (struct filesystem_call_result){
			.status = FILESYSTEM_STATUS_NOT_DIRECTORY,
			.transport_status = SYSCALL_STATUS_OK,
		};
	syscall_status_t status = cap_delegate(root_capability, vfs_pid, CAP_CALL | CAP_READ, &probe);
	if (status == SYSCALL_STATUS_OK) status = cap_drop(probe);
	if (status != SYSCALL_STATUS_OK)
		return (struct filesystem_call_result){
			.status = FILESYSTEM_STATUS_NONE,
			.transport_status = status,
		};
	struct vfs_mount* mount = calloc(1u, sizeof(*mount));
	if (mount == NULL)
		return (struct filesystem_call_result){
			.status = FILESYSTEM_STATUS_NONE,
			.transport_status = SYSCALL_STATUS_FAILED,
		};
	mount->path = path_copy(path, path_size);
	if (mount->path == NULL) {
		free(mount);
		return (struct filesystem_call_result){
			.status = FILESYSTEM_STATUS_NONE,
			.transport_status = SYSCALL_STATUS_FAILED,
		};
	}
	mount->id = allocate_mount_id();
	mount->path_size = path_size;
	mount->root_cap = root_capability;
	mount->root_info = info;
	mount->flags = flags;
	mount->read_only = (flags & VFS_MOUNT_READ_ONLY) != 0u || (info.flags & FILESYSTEM_NODE_READ_ONLY) != 0u;
	mount->synthetic = synthetic;
	*out_mount = mount;
	return (struct filesystem_call_result){
		.status = FILESYSTEM_STATUS_OK,
		.transport_status = SYSCALL_STATUS_OK,
	};
}

static bool install_mount(const struct cap_request* call, const char* path, size_t path_size, cap_id_t root_capability,
		uint32_t flags, bool synthetic) {
	struct vfs_mount* mount = NULL;
	struct filesystem_call_result result = prepare_mount(path, path_size, root_capability, flags, synthetic, &mount);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
		return reply_call_failure(call, result);
	insert_mount(mount);
	if (reply_domain(call, FILESYSTEM_STATUS_OK)) return true;
	unlink_mount(mount);
	free_mount_record(mount);
	return false;
}

static struct filesystem_call_result inspect_path(
		const char* path, size_t path_size, struct filesystem_node_handle* out_node) {
	struct vfs_mount* mount = find_mount(path, path_size);
	if (mount == NULL)
		return (struct filesystem_call_result){
			.status = FILESYSTEM_STATUS_NOT_FOUND,
			.transport_status = SYSCALL_STATUS_OK,
		};
	return open_raw_node(mount, path, path_size, CAP_READ, out_node);
}

static bool handle_mount(const struct cap_request* call, const void* data) {
	struct vfs_mount_request request;
	struct filesystem_node_handle node = {.capability = CAP_ID_INVALID};
	struct filesystem_call_result result;
	const char* path;
	size_t expected_size;
	size_t parent_size;
	bool synthetic = false;

	if (!request_has_rights(call, CAP_CALL | CAP_MANAGE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header) ||
			(request.flags & ~VFS_MOUNT_READ_ONLY) != 0u || request.root_capability == CAP_ID_INVALID)
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	struct vfs_mount* existing = find_exact_mount(path, request.path_size);
	if (existing != NULL) {
		if (existing->root_cap == request.root_capability && existing->flags == request.flags)
			return reply_domain(call, FILESYSTEM_STATUS_OK);
		return reply_domain(call, FILESYSTEM_STATUS_ALREADY_EXISTS);
	}
	result = inspect_path(path, request.path_size, &node);
	if (result.transport_status != SYSCALL_STATUS_OK) return reply_call_failure(call, result);
	if (result.status == FILESYSTEM_STATUS_OK) {
		if (node.capability != CAP_ID_INVALID) (void)cap_drop(node.capability);
		if (node.info.type != FILESYSTEM_NODE_DIRECTORY) return reply_domain(call, FILESYSTEM_STATUS_NOT_DIRECTORY);
	}
	else if (result.status == FILESYSTEM_STATUS_NOT_FOUND && request.path_size == 1u && mounts == NULL) {
		synthetic = true;
	}
	else if (result.status == FILESYSTEM_STATUS_NOT_FOUND && request.path_size > 1u) {
		synthetic = true;
		parent_size = request.path_size;
		while (parent_size > 1u && path[parent_size - 1u] != '/') parent_size--;
		if (parent_size > 1u) parent_size--;
		result = inspect_path(path, parent_size, &node);
		if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
			return reply_call_failure(call, result);
		if (node.capability != CAP_ID_INVALID) (void)cap_drop(node.capability);
		if (node.info.type != FILESYSTEM_NODE_DIRECTORY) return reply_domain(call, FILESYSTEM_STATUS_NOT_DIRECTORY);
	}
	else {
		return reply_call_failure(call, result);
	}
	return install_mount(call, path, request.path_size, request.root_capability, request.flags, synthetic);
}

static bool remove_mount(const struct cap_request* call, struct vfs_mount* mount) {
	syscall_status_t status;

	if (mount == NULL) return reply_domain(call, FILESYSTEM_STATUS_OK);
	if (mount_has_children(mount)) return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	status = cap_drop(mount->root_cap);
	if (status != SYSCALL_STATUS_OK) return reply_transport(call, status);
	unlink_mount(mount);
	detach_mount_directories(mount->id);
	free(mount->path);
	free(mount);
	return reply_domain(call, FILESYSTEM_STATUS_OK);
}

static bool handle_unmount(const struct cap_request* call, const void* data) {
	struct vfs_path_request request;
	const char* path;
	size_t expected_size;

	if (!request_has_rights(call, CAP_CALL | CAP_MANAGE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header))
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return remove_mount(call, find_exact_mount(path, request.path_size));
}

static bool handle_replace_mount(const struct cap_request* call, const void* data) {
	struct vfs_mount_request request;
	struct vfs_mount* replacement = NULL;
	const char* path;
	size_t expected_size;
	if (!request_has_rights(call, CAP_CALL | CAP_MANAGE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || request.path_size == 0u ||
			request.path_size > CAP_MAX_REQUEST_SIZE - sizeof(request) ||
			(expected_size = sizeof(request) + request.path_size) != call->request_size ||
			call->response_capacity < sizeof(struct filesystem_response_header) ||
			(request.flags & ~VFS_MOUNT_READ_ONLY) != 0u || request.root_capability == CAP_ID_INVALID)
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	path = (const char*)data + sizeof(request);
	if (!absolute_path_valid(path, request.path_size)) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	struct vfs_mount* existing = find_exact_mount(path, request.path_size);
	if (existing == NULL) return reply_domain(call, FILESYSTEM_STATUS_NOT_FOUND);
	if (existing->root_cap == request.root_capability) {
		if (existing->flags == request.flags) return reply_domain(call, FILESYSTEM_STATUS_OK);
		return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	}
	struct filesystem_call_result result = prepare_mount(
			path, request.path_size, request.root_capability, request.flags, existing->synthetic, &replacement);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK)
		return reply_call_failure(call, result);
	syscall_status_t status = cap_drop(existing->root_cap);
	if (status != SYSCALL_STATUS_OK) {
		free_mount_record(replacement);
		return reply_transport(call, status);
	}
	unlink_mount(existing);
	detach_mount_directories(existing->id);
	free_mount_record(existing);
	insert_mount(replacement);
	return reply_domain(call, FILESYSTEM_STATUS_OK);
}

static bool handle_replace_root(const struct cap_request* call, const void* data) {
	static const char root_path[] = "/";
	static const char boot_path[] = "/boot";
	struct vfs_replace_root_request request;
	struct vfs_mount* new_root = NULL;
	struct vfs_mount* new_boot = NULL;
	if (!request_has_rights(call, CAP_CALL | CAP_MANAGE)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &request, sizeof(request)) || call->request_size != sizeof(request) ||
			call->response_capacity < sizeof(struct filesystem_response_header) || request.reserved != 0u ||
			(request.root_flags & ~VFS_MOUNT_READ_ONLY) != 0u || request.root_capability == CAP_ID_INVALID ||
			request.boot_capability == CAP_ID_INVALID || request.root_capability == request.boot_capability)
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	struct vfs_mount* root = find_exact_mount(root_path, sizeof(root_path) - 1u);
	struct vfs_mount* boot = find_exact_mount(boot_path, sizeof(boot_path) - 1u);
	if (root != NULL && boot != NULL && root->root_cap == request.root_capability &&
			root->flags == request.root_flags && boot->root_cap == request.boot_capability &&
			boot->flags == VFS_MOUNT_READ_ONLY)
		return reply_domain(call, FILESYSTEM_STATUS_OK);
	if (root == NULL || boot != NULL || mounts != root || root->next != NULL ||
			root->root_cap == request.root_capability)
		return reply_domain(call, FILESYSTEM_STATUS_BUSY);
	struct filesystem_call_result result = prepare_mount(
			root_path, sizeof(root_path) - 1u, request.root_capability, request.root_flags, true, &new_root);
	if (result.transport_status == SYSCALL_STATUS_OK && result.status == FILESYSTEM_STATUS_OK)
		result = prepare_mount(
				boot_path, sizeof(boot_path) - 1u, request.boot_capability, VFS_MOUNT_READ_ONLY, true, &new_boot);
	if (result.transport_status != SYSCALL_STATUS_OK || result.status != FILESYSTEM_STATUS_OK) {
		free_mount_record(new_boot);
		free_mount_record(new_root);
		return reply_call_failure(call, result);
	}
	syscall_status_t status = cap_drop(root->root_cap);
	if (status != SYSCALL_STATUS_OK) {
		free_mount_record(new_boot);
		free_mount_record(new_root);
		return reply_transport(call, status);
	}
	unlink_mount(root);
	detach_mount_directories(root->id);
	free_mount_record(root);
	insert_mount(new_root);
	insert_mount(new_boot);
	return reply_domain(call, FILESYSTEM_STATUS_OK);
}

static bool dispatch_service(
		const struct cap_request* call, const void* data, const struct filesystem_request_header* header) {
	switch (header->op) {
	case VFS_OP_OPEN:
		return handle_open(call, data);
	case VFS_OP_CREATE_FILE:
		return handle_create(call, data, FILESYSTEM_NODE_FILE);
	case VFS_OP_CREATE_DIRECTORY:
		return handle_create(call, data, FILESYSTEM_NODE_DIRECTORY);
	case VFS_OP_REMOVE:
		return handle_remove(call, data);
	case VFS_OP_RENAME:
		return handle_rename(call, data);
	case VFS_OP_MOUNT:
		return handle_mount(call, data);
	case VFS_OP_UNMOUNT:
		return handle_unmount(call, data);
	case VFS_OP_REPLACE_ROOT:
		return handle_replace_root(call, data);
	case VFS_OP_REPLACE_MOUNT:
		return handle_replace_mount(call, data);
	default:
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	}
}

static bool dispatch_directory(const struct cap_request* call, struct vfs_directory* directory, const void* data,
		const struct filesystem_request_header* header) {
	switch (header->op) {
	case VFS_DIRECTORY_OP_INFO:
		return handle_directory_info(call, directory, data);
	case VFS_DIRECTORY_OP_ENUMERATE:
		return handle_directory_enumerate(call, directory, data);
	case VFS_DIRECTORY_OP_OPEN:
		return handle_directory_open_path(call, directory, data, FILESYSTEM_NODE_INVALID);
	case VFS_DIRECTORY_OP_CREATE_FILE:
		return handle_directory_open_path(call, directory, data, FILESYSTEM_NODE_FILE);
	case VFS_DIRECTORY_OP_CREATE_DIRECTORY:
		return handle_directory_open_path(call, directory, data, FILESYSTEM_NODE_DIRECTORY);
	case VFS_DIRECTORY_OP_REMOVE:
		return handle_directory_remove(call, directory, data, false);
	case VFS_DIRECTORY_OP_RENAME:
		return handle_directory_rename(call, directory, data);
	case VFS_DIRECTORY_OP_REMOVE_DEFERRED:
		return handle_directory_remove(call, directory, data, true);
	case VFS_DIRECTORY_OP_SYNC:
		return handle_directory_sync(call, directory, data);
	default:
		return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	}
}

static bool dispatch_request(const struct cap_request* call, const void* data) {
	struct filesystem_request_header header;
	struct vfs_directory* directory;

	if (!request_has_rights(call, CAP_CALL)) return reply_transport(call, SYSCALL_STATUS_DENIED);
	if (!copy_request(call, data, &header, sizeof(header))) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	if (call->object_id == VFS_SERVICE_OBJECT_ID) return dispatch_service(call, data, &header);
	directory = find_directory(call->object_id);
	if (directory == NULL) return reply_transport(call, SYSCALL_STATUS_BAD_ARGUMENT);
	return dispatch_directory(call, directory, data, &header);
}

static bool advertise_vfs(void) {
	const struct registry_service_selector selector = {
		.namespace_path = VFS_NAMESPACE,
		.protocol = VFS_PROTOCOL_NAME,
		.major = VFS_PROTOCOL_VERSION_MAJOR,
		.service = VFS_SERVICE_NAME,
	};
	struct self_info self;
	struct registry_call_result result;
	syscall_status_t status;

	status = process_self_info(&self);
	if (status != SYSCALL_STATUS_OK || self.pid == PROCESS_PID_INVALID) return false;
	if (self.self_cap != CAP_ID_INVALID) (void)cap_drop(self.self_cap);
	if (self.address_space_cap != CAP_ID_INVALID) (void)cap_drop(self.address_space_cap);
	if (self.main_thread_cap != CAP_ID_INVALID) (void)cap_drop(self.main_thread_cap);
	if (self.domain_cap != CAP_ID_INVALID) (void)cap_drop(self.domain_cap);
	vfs_pid = self.pid;
	status = channel_create(&vfs_endpoint, &vfs_activity);
	if (status != SYSCALL_STATUS_OK) return false;
	status = cap_publish(vfs_endpoint,
			VFS_SERVICE_OBJECT_ID,
			vfs_pid,
			VFS_SERVICE_CLIENT_RIGHTS | CAP_DELEGATE,
			CAP_ID_INVALID,
			&vfs_service_cap);
	if (status != SYSCALL_STATUS_OK) return false;
	result = registry_advertise(&selector, VFS_PROTOCOL_VERSION_MINOR, vfs_service_cap, VFS_SERVICE_CLIENT_RIGHTS);
	return result.status == REGISTRY_STATUS_OK && result.transport_status == SYSCALL_STATUS_OK;
}

static void handle_channel_event(const struct channel_event* event) {
	struct vfs_directory* directory;

	if (event->type != CHANNEL_EVENT_CAP_ZERO_GRANTS || event->object_id == VFS_SERVICE_OBJECT_ID) return;
	directory = find_directory(event->object_id);
	if (directory == NULL || cap_unpublish_if_unused(vfs_endpoint, event->object_id) != SYSCALL_STATUS_OK) return;
	unlink_directory(directory);
	release_directory(directory);
}

int vfs_server_run(void) {
	struct cap_request call;
	bool received;
	syscall_status_t status;

	if (!advertise_vfs()) {
		printf("vfs: advertisement failed\n");
		return 1;
	}
	printf("vfs: advertised %s/%s@%u.%u/%s\n",
			VFS_NAMESPACE,
			VFS_PROTOCOL_NAME,
			VFS_PROTOCOL_VERSION_MAJOR,
			VFS_PROTOCOL_VERSION_MINOR,
			VFS_SERVICE_NAME);

	for (;;) {
		do {
			received = false;
			status = channel_recv(vfs_endpoint, &call, request_buffer, sizeof(request_buffer), &received);
			if (status != SYSCALL_STATUS_OK) {
				printf("vfs: channel receive failed: %u\n", (unsigned)status);
				return 1;
			}
			if (received && !dispatch_request(&call, request_buffer)) printf("vfs: channel reply failed\n");
		} while (received);
		do {
			struct channel_event event;
			received = false;
			status = channel_event_recv(vfs_endpoint, &event, &received);
			if (status != SYSCALL_STATUS_OK) return 1;
			if (received) handle_channel_event(&event);
		} while (received);
		struct signal_message activity;
		status = signal_wait(vfs_activity, &activity);
		if (status != SYSCALL_STATUS_OK) return 1;
	}
}
