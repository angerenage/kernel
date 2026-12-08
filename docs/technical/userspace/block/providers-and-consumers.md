# Block providers and consumers

The shared interface hides transport command formats, but provider behavior is not identical. This page records only differences visible at the block boundary.

## SATA

`sata_driver_run()` in `userspace/programs/sata_driver/src/sata.c` opens an exclusive AHCI port transport, identifies the disk, validates DMA geometry, and probes read plus supported flush commands before starting `ata_block_service_run()`.

The published device is writable and nonremovable. Its maximum transfer count is constrained by AHCI's byte maximum and by the selected ATA addressing command. Read and write callbacks issue DMA commands through the same provider-allocated AHCI buffer. Flush is advertised only from IDENTIFY capability bits.

SATA does not expose transport task-file details through the block response. Any backend false result becomes `SYSCALL_STATUS_FAILED`.

## SATAPI

`satapi_driver_run()` in `userspace/programs/satapi_driver/src/satapi.c` waits for media before publication, reads physical capacity, and probes block zero. It then uses the same ATA block service with only a read callback.

The published device is read-only, removable, and has no flush support. The device-manager resource stores only reader rights. Writable open therefore fails during resource acquisition and consumers must use the read-only fallback.

The driver checks TEST UNIT READY before opening a root and before each media operation. REQUEST SENSE distinguishes no-media and not-ready states and reports unit attention as a media change. Any of these states withdraws the current block child and its sessions. The driver waits for ready media, reads its capacity again, probes block zero, and publishes a fresh child with the new geometry.

## USB mass storage

`usb_msc_initialize()` in `userspace/programs/usb_storage_driver/src/bot.c` validates a SCSI transparent Bulk-Only interface, waits for readiness, reads capacity, records the removable bit from INQUIRY, reads the write-protect state with MODE SENSE(6), and probes block zero. For writable media it also tests SYNCHRONIZE CACHE(10). `usb_msc_block_service_run()` then publishes the block child with the discovered properties and resource rights.

Reads and writes use SCSI READ or WRITE(10) when the interval fits, otherwise READ or WRITE(16). Flush uses SYNCHRONIZE CACHE(10) when the initialization probe succeeds. Data is copied through 4096-byte USB transport messages rather than passed as a device DMA mapping.

For removable USB media the service sends TEST UNIT READY before opening a root and before each media operation. Failure withdraws the current block child and its sessions. The driver then retries initialization until media is ready, including capacity and capability probes, before publishing a fresh child. Fixed USB disks do not pay this readiness check on each operation.

## Partition driver

`partition_driver_run()` in `userspace/programs/partition_driver/src/partition.c` is a block consumer and device-tree transformer. It opens a disk, probes GPT first, and falls back to a legacy MBR only when GPT is absent rather than corrupt. It allocates provider buffers and uses `block_read()` so 512-byte metadata can be read from devices with a different logical block size.

`partition_service_run()` derives provider-enforced slice roots and attaches them to children with `block:partition` and `block:device`. It also publishes a scheme-specific compatible ID and immutable geometry properties. The partition driver does not proxy later reads or writes.

`userspace/config/boot_drivers.yaml` and `userspace/config/drivers.yaml` bind the partition driver to `block:disk`. They bind FAT32 to the EFI System Partition GUID, MBR types `0x0b` and `0x0c`, and the generic `block:partition` fallback. Catalog selection is documented in [driver catalogs and matching](../device-manager/catalog-and-matching.md).

## FAT32

`fat32_volume_open()` in `userspace/programs/fat32_driver/src/volume.c` tries a writable block session and then a read-only session. It allocates a 512-byte probe buffer plus a one-device-block scratch buffer and reads the boot sector through `block_read()`.

After validation it replaces the probe buffer with an I/O buffer sized for up to 128 filesystem sectors, bounded by the provider's maximum transfer bytes, and allocates a one-sector FAT buffer. Volume reads and writes convert filesystem sector indices to byte offsets and call the shared byte-range helpers. Volume close releases all three block buffers before closing the session.

FAT32 is a consumer of the block protocol and a provider of the raw filesystem protocol. VFS never issues block calls. The separation is described in the [VFS implementation](../vfs/index.md).

## Comparison

| Behavior | SATA | SATAPI | USB storage |
|---|---|---|---|
| Shared provider | ATA block service | ATA block service | USB block service |
| Buffer transport | AHCI DMA mapping | AHCI DMA mapping | IPC copies through USB transport |
| Writable flag | Yes | No | MODE SENSE write-protect state |
| Flush flag | IDENTIFY-dependent | No | SYNCHRONIZE CACHE probe |
| Removable flag | No | Yes | INQUIRY bit |
| Geometry refresh | None | Withdraw and republish | Withdraw and republish when removable |

Hardware command construction remains in each driver and is outside this chapter.

Continue with [transfer buffer ownership](buffers-and-dma.md) or [limits and test coverage](concurrency-failures-and-tests.md).
