# Process Domain capabilities

The kernel provider exposes the hierarchy from [core process domains](../core/execution/process-domains.md). It does not interpret users, contexts, environments, or account policy.

The privileged kernel resource directory exposes `KERNEL_RESOURCE_TYPE_PROCESS_DOMAIN`, returning the permanent root domain with `PROCESS_DOMAIN_FULL_RIGHTS`. It is not automatically advertised to ordinary clients. The `self` syscall remains the bootstrap identity query and includes a new owned `domain_cap`, restricted to `CAP_CALL | CAP_EXEC | CAP_DELEGATE`. Every successful query returns fresh grants; callers drop unused handles.

`SYSCALL_CREATE_PROCESS` no longer exists. `process_create(domain_cap, name, name_length, &response)` invokes `PROCESS_DOMAIN_OP_CREATE_PROCESS`, with an inline, NUL-terminated name and the original pair of process and address-space grants. The boot-module loader also requires an explicit domain with `CAP_EXEC`; only the initial kernel launch uses the core root directly. Until the Context Manager is introduced, init launches boot modules in the root domain and the userspace ELF loader uses its own domain capability for all programs.

| Operation | Required right (in addition to `CAP_CALL`) |
| --- | --- |
| Info, list processes and list children | `CAP_READ` |
| Create process | `CAP_EXEC` |
| Create child domain | `CAP_ALLOCATE` |
| Acquire an existing direct child | `CAP_MANAGE` |
| Terminate subtree | `CAP_DESTROY` |
| Wait for subtree termination | `CAP_WAIT` |

Child enumeration may be recursive; acquisition is limited to direct children and cannot exceed the source rights. A newly created child grants its creator full domain rights. These grants are independent root grants in the capability forest: domain ancestry is not delegation ancestry. Termination closes the core subtree, not the grants.

One kernel routing object retains its domain while published. Its zero-grants event conditionally unpublishes only with no active calls; this releases the retained domain. The final core reference and the absence of member processes and children determine collection. The root is permanent. A retained routing-object identity is checked under the capability topology lock before grant publication to avoid reuse of an object ID across concurrent collection and publication.

The provider validates response capacity before creating resources. As with other existing kernel providers, a response-copy race in the generic capability-call transport after a successful handler may leave caller-owned grants until process teardown; this patch does not change that generic transport contract.
