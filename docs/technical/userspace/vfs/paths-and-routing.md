# Paths and namespace routing

Absolute VFS paths are normalized byte strings. `/` is the root. Other paths must begin with `/` and the suffix must pass `filesystem_relative_path_valid()` from `userspace/runtime/filesystem.c`.

## Raw path rules

A raw relative path has no leading or trailing slash, no empty component, and no `.` or `..` component. Each component is at most 255 bytes. Paths are length-delimited, not NUL-terminated, and the validators do not require UTF-8.

`vfs_absolute_path_valid()` in `userspace/programs/vfs/lib/vfs.c` and the private server validator enforce the same absolute rules. The runtime validates before sending, and the server repeats validation against untrusted request bytes.

## VFS directory paths

`vfs_relative_path_valid()` in `lib/path.c` accepts `.` and `..` components for operations on an opened VFS directory. `vfs_resolve_directory_path()` applies them lexically to the directory's saved absolute path. `..` at `/` remains at `/`.

The result is normalized before routing. A relative request can therefore move above the opened directory. Directory capabilities are namespace starting points, not confinement roots. Their authority is limited by capability rights, not by preventing upward traversal.

The VFS process has no current-directory state. The C runtime takes ownership of the working-directory capability from `PROCESS_STARTUP_CAP_WORKING_DIRECTORY` through `filesystem_set_working_directory()`. Replacement is synchronized and drops the displaced grant unless the ID is unchanged. Snapshot getters return a borrowed ID valid until the next replacement. Helpers such as `fopen()` use that VFS directory for relative paths and acquire the global VFS service only for absolute paths. Shell-launched programs inherit the shell's current directory capability.

## Mount selection

Mounts are stored in descending path-length order by `insert_mount()`. `find_mount()` returns the first component-boundary prefix, which implements longest-prefix selection. `/data/cache` wins over `/data` for a path below the nested mount.

`relative_path()` removes the selected mount prefix. The VFS then sends the remaining complete relative path to the mount's raw root. It does not open and retain every intermediate component.

Open and create use `filesystem_directory_open()` or the matching creation helper. Remove and rename call the raw root directly. A rename whose two paths select different mount records returns `FILESYSTEM_STATUS_CROSS_FILESYSTEM`.

Paths at or above a mount are protected by `mount_at_or_below()`. Remove and rename return busy rather than hiding or relocating a mount. Renaming within one mount preallocates replacement paths for every affected open VFS directory, invokes the raw rename, then installs those path updates only after success.

Mount lookup does not consult the registry after installation. If a retained raw root stops responding, the mount remains selected and its transport failures are forwarded.

See [mount lifecycle](mount-lifecycle.md) for topology changes and [opened nodes](opened-nodes-and-operations.md) for the capability returned after routing.
