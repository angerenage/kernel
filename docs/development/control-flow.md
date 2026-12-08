# Control flow and C extensions

I favor code whose operations and flow remain explicit. Unusual C constructs and compiler extensions are not inherently bad, but they must not hide important effects or make debugging more difficult.

**The restrictions mentioned here apply to kernel code.** They do not automatically apply to userspace programs or tests running on the host, although the same precautions may still be desirable.

## Reserve `goto` for exit paths

In the kernel, `goto` must only be used to reach a shared **exit path with cleanup**, such as releasing resources, unlocking, or restoring state before returning.

This is useful when a function acquires several resources and must release them correctly after a failure without duplicating cleanup steps in every branch.

It must not be part of the algorithm's normal control flow. It must not jump back to an earlier step, simulate a loop, or jump between ordinary processing phases. These situations must use the usual C control structures.

## Forbid `setjmp` and `longjmp` in the kernel

The use of `setjmp` and `longjmp` is forbidden in the kernel.

Non-local jumps make execution flow and cleanup responsibilities harder to follow. They are especially problematic when they bypass functions that hold locks or resources that must be released explicitly.

The libc still provides these operations for userspace programs, particularly for compatibility with libraries that need them, such as FreeType. Their availability is not a recommendation to use them in project code.

Tests running on the host may also use them. However, I prefer to avoid them when ordinary returns can keep the code simpler and more robust.

## Forbid recursion in the kernel

Recursion is forbidden in the kernel, **even when its depth is expected to be bounded**.

An error in the stopping condition may be enough to exhaust a kernel stack, which has a limited size. An iterative implementation generally makes it possible to control the state and resources needed for the operation more explicitly.

I therefore prefer a loop or an explicit data structure over a recursive call, even when the recursive version initially appears shorter.

## Use Clang extensions with care

Clang extensions are among the tools available to the project. I am not trying to require exclusive use of standard C.

However, each construct should be evaluated based on how it affects readability, understanding of the generated code, and debugging. An extension should not be used only because it exists.

I generally prefer ordinary functions over complex macros. A macro should remain understandable enough that its resulting expressions and operations can be anticipated.

Whenever possible, I also let the compiler choose which functions to inline, simplify, or eliminate during optimization instead of adding many inlining directives.

For low-level operations, I first prefer to express the intended effect directly. When that does not provide the required guarantees, a more specific construct may be justified. Sophistication alone does not make it better.

## Keep cleanup explicit

I prefer release and state restoration operations to be visible in the code, including when they are part of a `goto cleanup` epilogue.

The `__attribute__((cleanup))` attribute can avoid explicit calls, but it also hides some behavior when a variable leaves its scope. I do not want it to become common throughout the kernel.

The tracing system uses this mechanism to manage its scopes. It is a development and debugging tool, so its constraints differ from those of ordinary kernel code. In this controlled area, `__attribute__((cleanup))` makes the implementation much simpler and is therefore an exception I accept. If an equally simple and more explicit solution appears, it may be preferred.

The goal is not to forbid every form of automation, but to keep lifetimes and effects understandable when reading the code.
