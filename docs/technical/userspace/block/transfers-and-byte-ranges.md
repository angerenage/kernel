# Transfers and byte ranges

The wire protocol transfers complete logical blocks. `block_read()` and `block_write()` in `userspace/lib/block/src/block.c` build arbitrary byte-range operations from those calls.

## Whole-block request validation

`transfer_blocks()` rejects a request unless:

- the session and buffer are present
- `block_count` is nonzero and no greater than `max_transfer_blocks`
- the block interval fits the session geometry
- `block_count * block_size` fits `uint32_t`
- the resulting byte count fits from `buffer_offset` to the end of the provider buffer

ATA and USB providers repeat these checks using their own stored geometry and buffer size. They then add the session's absolute block offset and call the transport backend.

A successful provider response is empty and acknowledges the complete requested block count. The protocol cannot represent a short successful completion. A backend that cannot complete the request returns an error, and the client rejects a successful call with a nonempty response.

## Arbitrary reads

`block_read()` requires a destination range large enough for `byte_count` and a scratch buffer at least one device block in size. It also verifies that total device capacity and the requested byte interval do not overflow.

The read flow is:

1. If the start is inside a block, read that whole block into scratch and copy the requested suffix to the destination.
2. Read the aligned middle directly into the destination in chunks of at most `max_transfer_blocks`.
3. If bytes remain, read one whole trailing block into scratch and copy its prefix.

The scratch buffer is provider-owned like every other block buffer. The helper uses only its first logical block.

## Arbitrary writes

`block_write()` applies the same range checks and rejects a session without `BLOCK_DEVICE_WRITABLE`.

The client sends one `BLOCK_OP_WRITE_BYTES` request containing the source buffer, scratch buffer, and complete byte interval. The provider handles each partial edge block with read-modify-write:

1. Read the complete block into scratch.
2. Replace only the requested bytes in scratch.
3. Write the complete block back.

The aligned middle is written directly from the source buffer in maximum-sized chunks. Bytes outside the requested range are preserved only when the prerequisite edge read and the following write both succeed. ATA and USB providers process the entire request in their single service loop, so another client operation cannot run between an edge read and write.

## Alignment and filesystem sectors

Byte offsets need not align to the provider's logical `block_size`. This is used when a filesystem sector size differs from the underlying device block size. The FAT32 volume layer converts filesystem sectors to byte offsets before calling the shared helpers.

Partition ranges are stricter. `partition_service_run()` converts table units to bytes and requires both offset and length to align to the parent device block size before deriving a slice.

## Transfer limits

`max_transfer_blocks * block_size` is constrained to `uint32_t` by the client open validation and ATA provider initialization. SATA further limits block count by ATA command encoding and AHCI's 4 MiB transport maximum. SATAPI uses AHCI's maximum divided by the physical media block size. USB storage uses a 128 KiB data limit divided by the media block size, capped at `UINT16_MAX` for READ or WRITE(10) compatibility.

The block client chunks only the aligned middle. A partial edge always consumes one block, so providers must advertise a maximum of at least one block. Open validation enforces a nonzero maximum.

## Failure and partial effects

The interface has no transaction spanning chunks. If a later read fails, bytes copied by earlier chunks remain in the destination. If a later write fails, earlier whole blocks and partial edges may already be on the device.

Providers map backend failure to `SYSCALL_STATUS_FAILED` and do not report how much hardware work completed. A failed transport command may therefore have changed media even though no completed-block count is returned. Callers must not treat an error as rollback.

## Flush

`block_flush()` first requires `BLOCK_DEVICE_FLUSH_SUPPORTED`, sends `BLOCK_OP_FLUSH`, and accepts only an empty successful response.

SATA advertises flush only when IDENTIFY reports FLUSH CACHE or FLUSH CACHE EXT support. Its backend chooses the extended command when available. SATAPI advertises neither write nor flush. USB storage tests SCSI SYNCHRONIZE CACHE(10) during initialization and advertises flush only for writable media when that command succeeds.

The request comment says writes completed before the request are committed. That is the protocol-level meaning exposed by a provider. There is no cross-session ordering mechanism beyond the provider's current single-threaded request loop, and no shared helper automatically flushes after writes.

FAT32's `fat32_volume_flush()` treats missing flush support as success after checking that the volume is writable. `fat32_volume_sync()` first updates dirty FSInfo state, then uses that behavior.

Continue with [providers and consumers](providers-and-consumers.md) or [concurrency and failure handling](concurrency-failures-and-tests.md).
