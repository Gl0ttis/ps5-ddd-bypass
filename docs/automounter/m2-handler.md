# M2Handler — Internal M.2 NVMe SSD Management

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20

The M2Handler subsystem (`_AutoMounter::M2Handler`) manages the PS5's internal M.2 NVMe expansion SSD slot. It handles formatting, filesystem checks, encryption key management, and format version tracking.

## Overview

The M2Handler is responsible for:
- **Formatting/unformatting** the M.2 drive (BFS filesystem)
- **Filesystem integrity checks** (fsck)
- **Encryption key management** for the drive's content
- **Format versioning** with integrity hashes
- **Device info queries** for status reporting

All public M2Handler functions are gated by a scope lock mechanism (`FUN_003fce90`) that serializes access and logs the operation name. Most operations delegate to private `_m2*()` implementations.

## Format / Unformat

### AM_M2Handler_M2Format
```c
int AM_M2Handler_M2Format(bool isAsync);  // 0x003e4680
```
Formats the M.2 drive. When `isAsync` is true, the format runs on a background thread with progress reporting via `M2HandlerStatus`. Delegates to the internal `_m2Format()` implementation.

### AM_M2Handler_M2Unformat
```c
int AM_M2Handler_M2Unformat(bool isAsync);  // 0x003e5af0
```
Unformats (wipes) the M.2 drive. **Requires debug menu mode** — the function checks `sceKernelGetDebugMenuModeForRcmgr()` and refuses to proceed if it returns anything other than 1. This is a destructive operation restricted to development/QA environments.

## Device Info

### AM_M2Handler_M2GetDeviceInfo
```c
int AM_M2Handler_M2GetDeviceInfo(SceAutoMounterM2DeviceInfo *out, bool enableLog);  // 0x003e6470
```
Populates a `SceAutoMounterM2DeviceInfo` structure (~0xFF bytes) with device information. When `enableLog` is `false` (0), errors are reported to the telemetry system via `AM_SetTelemetryErrorMessage`. When `true` (1), errors are logged directly via printf. Internally calls `_m2GetDeviceInfo()` which also computes an encrypted device ID.

### AM_M2Handler_M2GetDeviceInfo2
```c
int AM_M2Handler_M2GetDeviceInfo2(SceAutoMounterM2DeviceInfo2 *out, bool enableLog);  // 0x003e6d20
```
Extended version of `M2GetDeviceInfo`. Same internal path (`_m2GetDeviceInfo`) but passes `nullptr` for the encrypted device ID, skipping that computation. Same `enableLog` behavior: `false` reports errors to telemetry as `"m2GetDeviceInfo2"`, `true` logs directly.

## Filesystem Check

### AM_M2Handler_M2Fsck
```c
int AM_M2Handler_M2Fsck(bool isAsync);  // 0x003e6f70
```
Runs a filesystem consistency check on the M.2 drive. The scope lock is initialized with type `3` (versus `0` for format operations), indicating a different lock priority. When async, progress is reported through `M2HandlerStatus::fsckProgressCallback`.

## Encryption Keys

The M.2 drive uses per-device encryption keys managed through a keyring system.

### AM_M2Handler_M2RemoveEncryptionKeyFile
```c
int AM_M2Handler_M2RemoveEncryptionKeyFile(void);  // 0x003e97c0
```
Removes the encryption key file from the drive. Delegates to `AM_M2Handler_RemoveEncryptionKeyFile`.

### AM_M2Handler_UpdateEncryptionKeyPath
```c
void AM_M2Handler_UpdateEncryptionKeyPath(void);  // 0x003EE870
```
Updates the filesystem path where the encryption key is stored. Calls `sceCsbMgrServiceGetCurrentLocalSandboxId()` to determine the active sandbox, then adjusts the key file path accordingly. Called internally by `RemoveEncryptionKeyFile` before deletion.

### AM_M2Handler_RemoveEncryptionKeyFile
```c
int AM_M2Handler_RemoveEncryptionKeyFile(void);  // 0x003f1bc0
```
Low-level encryption key file removal.

## Format Versioning

The M.2 format version is tracked with an integrity hash to detect corruption or tampering. The magic value `0xCAFEBABE` is used as a constant in hash computation.

### AM_M2Handler_M2ReadFormatVersion
```c
int AM_M2Handler_M2ReadFormatVersion(uint32_t *version);  // 0x003e7fd0
```
Public entry point. Acquires a device lock, verifies the device status (must be mounted, status == 1), then calls the internal `ReadFormatVersion`.

### AM_M2Handler_ReadFormatVersion
```c
int AM_M2Handler_ReadFormatVersion(uint32_t *version);  // 0x003f2c80
```
Reads the format version and verifies its integrity:
1. Calls `accessFormatVersion(READ, ...)` to read the stored version, magic, and hash
2. Calls `calcHash(version, magic, expectedHash)` to compute the expected hash
3. Compares stored hash against computed hash — mismatch indicates corruption

### AM_M2Handler_M2WriteFormatVersion
```c
int AM_M2Handler_M2WriteFormatVersion(uint32_t version);  // 0x003e8530
```
Public entry point. Acquires device lock and verifies status before calling internal `WriteFormatVersion`.

### AM_M2Handler_WriteFormatVersion
```c
int AM_M2Handler_WriteFormatVersion(uint32_t version);  // 0x003f3080
```
Writes a new format version:
1. Sets magic to `0xCAFEBABE`
2. Calls `calcHash(version, magic, hash)` to compute the integrity hash
3. Calls `accessFormatVersion(WRITE, version, magic, hash)` to persist

### AM_M2Handler_M2Exists
```c
int AM_M2Handler_M2Exists(bool *exists);  // 0x003e89e0
```
Checks whether an M.2 drive is present. Delegates to `_m2Exists(exists, false)`.

## Status & Progress Callbacks

The `M2HandlerStatus` class tracks async operation progress.

| Function | Address | Description |
|----------|---------|-------------|
| `AM_M2Handler_M2HandlerStatus_FormatProgressCallback` | `0x003f3bf0` | Called during format with `SceFsBfsProgress` |
| `AM_M2Handler_M2HandlerStatus_UnformatProgressCallback` | `0x003f3d30` | Called during unformat with `SceFsBfsProgress` |
| `AM_M2Handler_M2HandlerStatus_FsckProgressCallback` | `0x003f4080` | Called during fsck with `SceFsBfsProgress` |
| `AM_M2Handler_M2HandlerStatus_GetPreviousM2FormatResult` | `0x003F3E60` | Returns `(bool isCompleted, int result, M2QACReport)` — completed when state & 0xFFFFFFFE == 2 |
| `AM_M2Handler_M2HandlerStatus_GetProgressOfM2Format` | `0x003F3F10` | Two-stage progress: format * 0.5 + QAC * 0.5 (states: 0=idle, 1=running, 2/3=done) |
| `AM_M2Handler_M2HandlerStatus_GetPreviousFsckResult` | `0x003f4200` | Returns last fsck result |
| `AM_M2Handler_M2HandlerStatus_GetProgressOfFsck` | `0x003f4280` | Returns current fsck progress |

## API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_M2Handler_M2Format` | `0x003E4680` | Format the M.2 drive |
| `AM_M2Handler_M2Unformat` | `0x003E5AF0` | Unformat (debug mode only) |
| `AM_M2Handler_M2GetDeviceInfo` | `0x003E6470` | Query device info (v1) |
| `AM_M2Handler_M2GetDeviceInfo2` | `0x003E6D20` | Query device info (v2) |
| `AM_M2Handler_M2Fsck` | `0x003E6F70` | Filesystem check |
| `AM_M2Handler_M2ReadFormatVersion` | `0x003E7FD0` | Read format version (locked) |
| `AM_M2Handler_M2WriteFormatVersion` | `0x003E8530` | Write format version (locked) |
| `AM_M2Handler_M2Exists` | `0x003E89E0` | Check if M.2 is present |
| `AM_M2Handler_M2RemoveEncryptionKeyFile` | `0x003E97C0` | Remove encryption key |
| `AM_M2Handler_UpdateEncryptionKeyPath` | `0x003EE870` | Update key file path |
| `AM_M2Handler_RemoveEncryptionKeyFile` | `0x003F1BC0` | Low-level key removal |
| `AM_M2Handler_ReadFormatVersion` | `0x003F2C80` | Read + verify hash |
| `AM_M2Handler_WriteFormatVersion` | `0x003F3080` | Compute hash + write |

## Kernel APIs Used

| API | Purpose |
|-----|---------|
| `sceKernelGetDebugMenuModeForRcmgr` | Checks debug menu mode for M.2 test features |
| `sceFsM2Format` / `sceFsM2Unformat` | Low-level M.2 format/unformat operations |
| `sceFsM2Fsck` | M.2 filesystem consistency check |
| `sceFsM2Mount` / `sceFsM2Unmount` | M.2 mount/unmount operations |
