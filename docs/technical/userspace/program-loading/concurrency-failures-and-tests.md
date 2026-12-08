# Program-loading concurrency, failures, and tests

The loader service and init supervisor are both event-driven, but they use different concurrency models. The loader owns all prepared state on one server thread. Init's main thread owns supervision state while detached workers convert blocking waits and timers into private calls.

## Loader serialization and lifetimes

`loader_server_run()` drains requests, then lifecycle events, then waits on its channel activity Signal. One static request buffer and the unprotected `loaded_programs` list are safe because dispatch is single-threaded. File reads, process creation, memory population, and `RUN` are synchronous, so one slow load delays every loader client.

Prepared state retains process control and metadata. Mapping authority transfers to the new process before `LOAD` replies. A load capability keeps the provider object reachable. Zero grants trigger conditional abandonment cleanup.

If the loader process terminates, process teardown drops its remaining process-control grants. The kernel reclaims each target that is still `NEW`, including its address space and transferred Mapping grants. Running processes are not tied to the lifetime of a process-control grant.

The server uses the `struct loader_loaded_program` address as its object ID. IDs can be reused after state is freed. Object unpublication prevents old grants from routing to reused state, but the identifiers are not stable or generation tagged.

## Loader rollback

Preparation failure destroys the partial process. Recorded mappings are explicitly unmapped, then process destruction reclaims process-owned grants and any mappings already transferred.

`LOAD` reply failure unpublishes and discards the prepared state. `CANCEL` and every `RUN` that reaches `process_run()` consume the load object. Failure revokes any caller result grants and destroys the process. A successful reply transfers process control to the client. Abandonment uses conditional unpublication.

## Init concurrency

Only init's main thread mutates `struct supervised_process` and readiness flags. Worker arguments are copied onto detached thread stacks by `process_spawn_detached_thread()`. Workers communicate through synchronous calls to a control object that accepts only init's PID.

Generations prevent stale retry and monitor messages from mutating a later launch. Registry Signals can coalesce, but each event only requests a full readiness rescan, so notification counts are not required.

## Provider and supervisor loss

The runtime loader cache uses `cap_valid()` and resolves a replacement after the old grant disappears. Concurrent `program_load()` calls serialize resolution and use of the cached grant. `RUN` and `CANCEL` operate on independent prepared-load grants and do not use this cache.

Registry exit is reported through the same generation-checked process monitor as other supervised services. Init invalidates its synchronized registry capability before scheduling restart. Other running supervised processes are terminated because their registry grants address the failed provider and their advertisements cannot be transferred. A replacement registry is launched before those processes can pass their startup guards.

Other provider exits use the transitive dependency policy in `supervisor_policy.c`. Only running dependents are terminated. Their own monitors schedule bounded restarts, and the main-loop guards hold them stopped until the replacement provider is ready.

Init itself has no supervisor. Returning from `supervisor_run()` terminates init with a nonzero result. The kernel does not rebuild userspace or relaunch it. Each supervised process has a kernel guardian record tied to init, so init teardown terminates the remaining supervised children.

## Test coverage

`userspace/programs/loader/test/lifecycle.c` is declared by the loader as the `loader_lifecycle` hosted test. It covers conditional abandonment unpublication, terminal unpublication, release of loader-owned process control, page-rounded writable and executable rejection, start-failure consumption, server result-grant rollback, malformed client response cleanup, concurrent cache use, and startup grant validation. `test/kernel_capability/process.c` covers reclamation when final process control disappears before start, exact process-targeted grant validation, and termination after guardian loss.

`userspace/programs/init/test/arguments.c` is declared by init as the `init` hosted test. It covers exact init argument payload validation, pointer-vector construction, bounded restart delay, the restart limit, stable-runtime reset, and transitive dependency selection. Kernel loader tests in `test/elf_loader/` cover the separate boot-module loader, not `userspace/programs/loader/`.

There are no focused tests for:

- userspace ELF parsing beyond the page-permission planning case
- region population, mapping transfer, or rollback
- loader request validation beyond the covered lifecycle and response cleanup paths
- init's configuration parser
- startup dependency ordering and registry readiness
- generation handling or monitor rearming after wait failure
- registry loss or init termination

The capability, process, memory, VFS, and registry test suites cover the substrate but not these composed flows.

Return to the [program loading and supervision index](index.md).
