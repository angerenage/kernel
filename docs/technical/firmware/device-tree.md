# Device Tree validation and traversal

`firmware/dt/dt.c` validates a flattened Device Tree and retains zero-copy views of its structure and strings blocks. `include/firmware/dt.h` defines node, property, and traversal interfaces.

## Blob validation

`dt_init()` accepts FDT versions 2 through 17 and blobs no larger than 16 MiB. `last_comp_version` must be nonzero and no newer than either the declared version or version 17. The parser validates the header size for the declared version, total size, block offsets, required alignment, block bounds, and pairwise non-overlap. A single atomic owner performs validation when first calls overlap.

For version 17, the declared structure size bounds parsing and bytes after `FDT_END` in that block must be zero. Older versions derive the structure limit from the next block. The memory reservation block is scanned as 16-byte address and size pairs until the zero pair. The parser validates its encoding and terminator, but does not apply or otherwise validate the described reservations.

The structure parser enforces one unnamed root, balanced nodes, a final `FDT_END`, and no tokens after the root closes. It checks node-name termination, zero alignment padding after names, property bounds, string-table name offsets, and version-specific property alignment. Ordinary property tail padding is not required to be zero.

## Node identities and traversal

A `dt_node` stores the byte offset of its `FDT_BEGIN_NODE` token in the structure block. It is not a pointer and it is not a stable identifier outside the retained blob. `dt_node_valid()` reparses from the structure start to prove that an offset is a real node boundary.

Traversal helpers parse tokens on demand. Child, sibling, parent, and depth-first operations do not allocate and do not recurse. Parent lookup and arbitrary-node validation scan from the beginning, so repeated use can be quadratic in blob size.

Properties are found only among the direct properties of a node. `dt_property` contains a borrowed pointer and byte count. Failed lookups leave caller outputs unchanged.

## Typed properties

Cell readers accept only one-cell and two-cell integers and decode big-endian values. String-list lookup requires every entry in the property to be NUL terminated, including entries after a match.

`dt_node_enabled()` treats a missing `status` property as enabled. Only the exact strings `ok` and `okay`, including their terminator, enable a node when the property exists.

`dt_node_by_phandle()` scans all nodes for `phandle` and `linux,phandle`. Values must occupy one cell. If both properties exist on a node they must agree. Zero, duplicate matches, malformed properties, and conflicting aliases make the lookup fail. No phandle index is retained.

## Guarantees and limits

Successful initialization proves structural validity under the checks above. It does not establish schema correctness, compatible-string meaning, valid register regions, enabled ancestors, or uniqueness of node names. Those checks belong to consumers and the helpers in `firmware/dt/device.c`.

The complete blob is retained as a fixed physical backing after physical-memory initialization. Node and property views remain borrowed from that claimed storage.

`test/dt_test.c` covers supported versions, block layouts, token and padding validation, traversal, property decoding, status handling, phandle ambiguity, malformed inputs, retry behavior, and concurrent first initialization.

See [Device discovery and address translation](device-discovery.md) for `compatible`, `reg`, and `ranges` processing.
