# Compilation, calls, and abstractions

I try to avoid dynamic mechanisms when a choice can be made at compile time. This is not a general ban on function pointers. The decision depends on the actual variability of the behavior and the cost of the abstraction.

These principles mainly concern the design of the kernel and its components. They complement the [architectural principles](../architecture/principles.md) without replacing the constraints of each interface.

## Resolve static choices before execution

When an implementation is known at compile time, I prefer a direct call over selection through a function table.

The main reason is **performance**. This avoids indirection on every call and gives the compiler more opportunities, particularly for inlining and interprocedural optimization.

I also prefer the build system to decide which implementations are compiled instead of relying on a runtime dispatch infrastructure.

The HAL illustrates this approach. Architectures provide the same interfaces, but the corresponding sources are selected at build time. Portable code then calls the available functions directly.

This organization is not always the easiest to navigate in the source tree because the same function may have several platform-specific implementations. However, I consider the resulting execution flow more direct, and choosing which files to compile normally belongs to the build system.

For a small local variation, a `#if` may be enough. For larger implementations, I prefer to select files in the build configuration.

## Choose between a direct call, `switch`, callback, and vtable

These mechanisms address different needs.

- **Direct call**: the only function to call is known at compile time. There is no reason to pass a function pointer only to preserve a formal separation.
- **`switch`**: several possible behaviors are known at compile time, but the one to execute depends on a value available only at runtime. Explicit dispatch makes the variants visible without requiring a vtable.
- **Callback**: a mechanism genuinely needs to call different functions supplied by its consumers. This is useful, for example, for interrupt handling in `core`, which cannot know in advance every handler associated with an interrupt source.
- **Vtable**: several instances of the same object type need to keep different behaviors, or explicit dispatch does not fit the model being used.

Exceptions may exist, but the default choice remains the most direct mechanism that can express the actual need.

### A deliberate architectural exception

The HAL calls `syscall_dispatch_user_frame()` directly even though this function belongs to `kernel`.

The kernel could have passed this function as a callback to preserve a stricter dependency direction. In this case, however, only one function can be called, and it is known at compile time.

I chose to keep the direct link, even though it introduces a localized exception to the component boundaries.

Respecting the architecture matters, but it should not systematically impose unnecessary indirection on kernel execution paths. Any such exception must still remain explicit and justified. The normal responsibilities of the components are defined in the [code layers](../architecture/layers.md).

## Share code without creating new problems

I try to reduce duplication, but a small amount of repetition between architectures may be acceptable. Hardware details sometimes make a common helper more complex than a few separate implementations.

However, when the same logic is repeated several times **within one architecture**, it should be factored out.

For significant duplication across platforms, I first consider a shared helper. `paging_transaction` and `iommu_page_table` in `platforms/` are two examples.

These helpers sometimes use callbacks to adapt to their consumers. This is an acceptable tradeoff when it genuinely simplifies the whole system and avoids substantial duplication, although I try to limit this cost on critical paths.

If a helper becomes too large, accumulates parameters, or hides flaws in a common interface, the interface should be reconsidered or the mechanism moved to a higher-level abstraction.

Code reuse must **reduce overall complexity**, not just the number of identical lines.
