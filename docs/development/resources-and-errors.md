# Resources, allocations, and errors

I try to keep object lifetimes, cleanup responsibilities, and recovery options after an error understandable.

Some rules are strict in the kernel. Others mainly express goals toward which the code should progress. The distinction matters, particularly when the current implementation retains historical exceptions.

## Propagate recoverable errors

Interfaces should return useful errors that represent what happened well enough for their consumers to decide how to respond.

It is better to propagate an error to the level that can handle it than to cause an immediate panic.

However, a panic is justified when a situation is truly unrecoverable or a fundamental invariant has been violated. Continuing in a state whose consistency can no longer be guaranteed is not necessarily safer.

There is no universal rule for classifying every error. Return codes, guarantees, and unrecoverable cases depend on the responsibilities of each interface.

## Keep resource domains understandable

I try to keep objects and their allocations within clearly defined domains. It should remain possible to understand who creates a resource, who uses it, and who must release it.

I do not impose a single ownership or lifetime convention on every component because their constraints differ too much depending on the context.

However, I prefer explicit cleanup operations, in line with the [control flow principles](control-flow.md).

## Avoid large global buffers

Global variables are not forbidden. Some represent permanent state or must remain available even during a failure, particularly in diagnostic mechanisms.

However, I want to avoid large static buffers, especially when they are only used during a limited phase such as boot.

Such buffers may be necessary before allocators are initialized. Once they are no longer useful, however, it is better to reclaim their memory when this can be done without introducing too much complexity.

A mechanism for reclaiming some initialization data could be useful in the future, but none is currently planned. Even so, large reservations should not be retained indefinitely just because they were created before the memory manager started.

Once allocators are available, an explicit allocation is generally preferable to a large global buffer. It can be sized according to actual needs and released later if its lifecycle allows it. This remains true even when the allocation ultimately needs to last for the entire kernel execution.

## Forbid VLAs in the kernel

Variable-length arrays (*VLAs*) are **forbidden in kernel code**.

They reserve an amount of stack space determined at runtime, which makes stack use less predictable. Kernel stacks are limited, so this variability can lead to an overflow that is difficult to control.

Sizes known at compile time should be preferred where appropriate, or explicit allocations when the size genuinely depends on the data being handled.

At least one historical VLA still exists in memory initialization before allocators are available. This exception does not allow new uses and must be fixed.

## Limit allocations on critical paths

Allocations on sensitive paths, particularly those related to interrupts or some critical sections, should be avoided when they add unnecessary cost or a dependency on the allocator.

However, I have not yet enforced this constraint systematically. Some allocations remain because avoiding them would have required additional complexity that was not a priority when they were implemented.

This is therefore an **improvement goal**, not a guarantee that is already met everywhere. The same applies more broadly to some performance, security, and safety requirements. Their design matters, but they still require measurements, tests, and dedicated work.
