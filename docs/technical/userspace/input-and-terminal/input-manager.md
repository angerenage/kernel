# Input manager aggregation

`userspace/programs/input_manager/` provides the single `input/manager@1.0/default` service. It discovers every compatible logical input advertisement and converts provider-specific control IDs into an aggregate retained history.

## Initialization

`input_manager_initialize()` allocates the event ring, retains the process self capability, creates activity and event Signals, creates the service channel, and publishes object `1`. It starts a detached capability-server thread before advertising the service.

The manager installs a registry watch for `devices/input@1.0`. A detached `registry_waiter()` converts each watch notification into a dirty flag and a coalesced private wakeup. `input_manager_run()` is the only thread that reconciles the source list or advances upstream cursors.

The process accepts no application capabilities.

## Discovery and stable enumeration

`reconcile_sources()` enumerates registry metadata in pages of eight. It first queries the total and then requires every page to report the same total. A changing enumeration is retried up to three times. Continued churn marks the registry dirty and defers reconciliation without failing the process.

Sources are keyed by registry selector. A metadata change removes and reacquires the source. After a registry revision, `source_identity_is_same()` also compares provider PID and service metadata so a replacement using the same selector is not mistaken for the old object.

## Source attachment

`attach_source()` performs the following steps:

1. Acquire the exact advertised service and verify owner, selector, version, and exact client rights.
2. Read `struct input_get_info_response` and enforce manager limits.
3. Copy every control and output descriptor page.
4. Validate descriptor IDs, kinds, codes, ranges, and uniqueness.
5. Acquire the provider's event Signal.
6. Start one joinable `source_waiter()` thread.
7. Allocate a nonzero aggregate source ID, link the source into the topology, publish a `SOURCE_ADDED` frame, and notify consumers. An incomplete attachment is removed from the topology before its waiter, grants, descriptors, and object are released.

The current limits in `input_manager.h` are 1024 sources, 1024 control descriptors per source, 1024 output descriptors, 128 output values in one batch, and 128 records in one input frame.

Malformed services are quarantined and their grants and metadata are released. One manager-owned timer advances a retry policy generation every second while quarantined sources exist. Reconciliation removes and reacquires each source once per generation, even when its registry identity has not changed.

## Event normalization

Each source waiter blocks on the provider Signal, sets `dirty`, and wakes the aggregation loop. `drain_source()` then reads from the source's private cursor until unavailable.

For every page it validates:

- consecutive sequence numbers, or a correctly reported history gap
- nondecreasing timestamps
- one upstream frame number and timestamp for a pending frame
- known control IDs and values valid for their descriptors
- frame size within 128 records
- standalone, frame-ending state-reset records

A history gap discards a partial frame and publishes one aggregate `SOURCE_RESET`. A valid control frame is copied into `struct input_manager_event` records with the aggregate source ID and descriptor semantics, then assigned new aggregate sequence and frame numbers.

An incomplete frame followed by upstream unavailable, malformed data, or a dead waiter deactivates and quarantines the source. Deactivation publishes `SOURCE_REMOVED`, increments the topology generation, joins the waiter, and drops provider grants.

## Output routing

`INPUT_MANAGER_OP_SET_OUTPUTS` requires write rights, an exact topology generation, an active source, unique output IDs, and values within copied descriptor ranges. The batch must not exceed the provider's advertised maximum.

The manager validates an output request under its state lock, marks that source output-busy, then releases the lock before calling `input_set_outputs()` synchronously. Aggregation and unrelated topology remain available during a slow provider call. Removal of the selected source is deferred until the call clears its busy state and wakes reconciliation, which keeps its grant and copied descriptors stable.

## Server concurrency and ownership

The detached server thread handles client calls while `input_manager_run()` owns discovery and upstream reads. A spin lock protects the source list, topology, and aggregate ring. Per-source dirty, dead, stopping, and output-busy flags use atomic operations because waiter and server threads access them without that lock.

The server delegates event-Signal grants directly to each caller and revokes a new grant if the reply fails. It drains channel lifecycle events but holds no per-client objects. Client departure therefore needs no manager-specific cleanup.

Continue with [keyboard state and text translation](keyboard-and-text.md) or [concurrency and failures](concurrency-failures-and-tests.md).
