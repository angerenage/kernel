# Interface evolution and versioning

I want the system to evolve without freezing its interfaces too early. The project is still experimental, and not every contract needs the same level of stability.

Internal kernel interfaces, its public interface, and protocols exchanged between userspace programs need to be distinguished. Changes to them do not have the same consequences for their consumers.

## Keep internal interfaces free to evolve

Interfaces between `core`, `kernel`, the HAL, and other internal components are compiled together. I want to retain the freedom to modify or replace them when a better organization appears, without artificially maintaining interfaces that are no longer useful.

Stable responsibilities and architectural principles therefore do not imply permanent stability for every internal function.

## Evolve the public kernel interface

Syscalls and structures exchanged between the kernel and userspace form a distinct boundary. They may be used by programs compiled independently from the kernel.

In the future, I want to make **the version of this interface explicit**. This should make it possible to clearly identify the contracts a program targets and organize their evolution.

## Version registry protocols

Protocols advertised in the registry currently have an identity and major and minor versions. The registry looks for a major version that matches the requested version and a minor version at least as high as the minimum specified by the client.

For a stable protocol, I want to use these versions according to the following contract.

- **A major version** changes when the interface is no longer compatible with clients of the previous version.
- **A minor version** may add operations or extend exchanged data as long as it remains compatible with older clients of the same major version. This compatibility must be **binary**. An already compiled client must continue to work without recompilation. Existing operation identifiers, offsets, and field meanings must therefore remain compatible. Additions must also preserve request and response formats accepted by older client implementations.

The registry selects advertisements based on their version numbers, but this comparison alone cannot guarantee that structures or operations are compatible. The contract is the responsibility of providers and the protocols themselves.

### `beta` means experimental

All currently versioned protocols are marked `beta`, although `experimental` would have been a more accurate term. Other interfaces are also considered experimental, even when they do not have a native versioning mechanism.

A change may therefore modify a `beta` protocol without increasing its major or minor version. The suffix primarily indicates that the protocol is still being defined. Its number must not be interpreted as a promise of backward compatibility.

## Do not freeze backward compatibility too early

So far, I have prioritized reducing technical debt and maintaining architectural consistency, including when this requires rewriting or removing existing mechanisms. I do not yet want to preserve interfaces only to avoid recompiling the project's programs.

These programs are rebuilt with the kernel, which makes coordinated changes relatively simple. The situation is different for external applications that are maintained independently and would need to be explicitly rebuilt or adapted after an incompatible interface change.

As long as there are few such external applications, I prefer to remain free to modify contracts when doing so genuinely improves the system. This policy will need to be reconsidered when migration costs become more significant.

The goal is to build interfaces that can last without imposing compatibility requirements now that would prevent poor choices from being corrected. This distinction complements the [architectural principles](../architecture/principles.md) and [code design principles](compilation-and-abstractions.md).
