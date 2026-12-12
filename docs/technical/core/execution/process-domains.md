# Process domains

A process domain is a core lifetime grouping. The permanent root has no parent. Every other domain has an immutable parent; every registered process has exactly one immutable domain. Domain ancestry does not grant authority over processes or imply anything about user identity, contexts, environments or capability ancestry.

## Creation and membership

`process_domain_create()` returns one owned domain reference. `process_create_in_domain()` explicitly selects a domain. The existing core `process_create()` inherits the current process's domain or uses the root in kernel-only execution. This compatibility path is retained until the domain capability protocol replaces the current process creation syscall.

A topology lock serializes child creation, process registration and subtree closure. PID publication and domain membership are installed together before the process ID becomes visible. Domain IDs are monotonic and are not recycled. Child and process enumeration is a bounded snapshot into kernel memory. IDs convey no authority, and offset pagination does not promise a stable snapshot across concurrent mutations.

## Lifetime

A domain remains active when it becomes empty. A nonroot domain is collected only when it has no registered processes, no child domains and no retained references. A process pins its domain until its final reference is released, even after PID removal. Children keep their parents structurally alive; dropping the last child may also collect empty, unreferenced ancestors. A future capability provider will own domain references for its routing objects. This core implementation does not inspect grant tables.

## Termination

`process_domain_terminate()` closes the target and all descendants under the topology lock, then requests process termination without holding that lock. A closed domain rejects both process and child admission. The first termination request for each domain fixes its exit code. Termination requests include NEW processes and defer cancellation of a calling member until its ordinary user-return cancellation point. They do not consume domain references, implicitly reap processes, or kill siblings.

A domain is TERMINATED when it has been closed and all processes in its subtree have stopped executing. The live-process count includes NEW, RUNNING and EXITING processes, but not zombies. Process exit and unregister notifications update the count idempotently. Zombies may remain registered until their ordinary process lifetime ends.

`process_domain_wait()` is non-consuming. It uses a scheduler wait queue and rechecks the state after wakeup. A member of the target subtree cannot wait for its own termination. Multiple observers can wait independently. The root is never collected, even if terminated.

The capability protocol, access checks, userspace wrappers, loader integration and grant lifecycle callbacks are intentionally not part of this core change.
