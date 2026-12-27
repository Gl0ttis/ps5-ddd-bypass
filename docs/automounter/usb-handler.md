# USB Handler — USB Storage Device Management

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20

The USB handler subsystem manages USB mass storage devices connected to the PS5. It covers device enumeration, mount/unmount operations, external HDD read/write mode switching, and access control.

## Overview

USB device management spans several classes:
- **`AutoMounter::UsbDeviceManager`** — low-level device registry (register, unregister, lookup by ID or path)
- **`AutoMounter::UsbHandler`** — mount/unmount orchestration
- **`AutoMounter`** (top-level) — public API wrappers that combine device lookup + handler calls
- **`AutoMount`** — filesystem-level operations (UFS mount, directory mapping)

The PS5 identifies USB devices by a `uint32_t deviceId` and tracks them through a `UsbDeviceInfo2` structure (~0x468 bytes) containing mount point, device file path, filesystem stats, and connection metadata.

## Device Discovery

### AM_GetUsbDeviceList
```c
int32_t AM_GetUsbDeviceList(uint32_t *idList, int *count, uint32_t filter);  // 0x003da2c0
```
Returns the list of connected USB device IDs. Wraps `UsbDeviceManager::getDeviceList()`. The `filter` parameter selects which device types to include.

### AM_GetUsbSubDeviceList
```c
int32_t AM_GetUsbSubDeviceList(uint32_t parentId, uint32_t *idList, int *count);  // 0x003da3b0
```
Returns sub-devices (partitions) of a parent USB device.

### AM_GetUsbDeviceInfo
```c
int32_t AM_GetUsbDeviceInfo(uint32_t deviceId, UsbDeviceInfo2 *info);  // 0x003da4a0
```
Public API. Retrieves device info by ID. Passes `includeDisconnectingDevice = false`, so devices in the process of disconnecting are excluded from results.

### AM_GetUsbDeviceInfo2
```c
int32_t AM_GetUsbDeviceInfo2(uint32_t deviceId, UsbDeviceInfo *info);  // 0x003d71d0
```
Alternative device info query returning the smaller `UsbDeviceInfo` structure. Internally resolves the device ID to a file path via `AM_UsbDeviceManager_GetDeviceFile`, then queries device info through a different path with logging enabled.

### AM_GetUsbThroughput
```c
int32_t AM_GetUsbThroughput(uint32_t deviceId, uint64_t *throughput);  // 0x003dac50
```
Queries the throughput capability of a USB device (via `AutoMounter::ExternalUtil::getUsbThroughput`).

### AM_UsbDeviceManager_GetDeviceInfoById
```c
int AM_UsbDeviceManager_GetDeviceInfoById(
    int *manager, uint32_t deviceId, UsbDeviceInfo2 *info, bool includeDisconnecting
);  // 0x0040b820
```
Low-level lookup by device ID. Acquires the device manager's mutex, finds the device in the internal registry, calls `_updateFsStat()` to refresh filesystem statistics, then copies the full 0x468-byte `UsbDeviceInfo2` structure to the output. Checks a DDD emulation flag (`g_ddd_usbDebugLogFlag`) for debug logging.

### AM_UsbDeviceManager_GetDeviceInfoByPath
```c
int32_t AM_UsbDeviceManager_GetDeviceInfoByPath(
    const char *deviceFilePath, UsbDeviceInfo2 *info, bool includeDisconnecting
);  // 0x0040bc60
```
Wraps `GetDeviceInfoById` — first resolves the device file path to an ID via `getDeviceId()`, then calls `GetDeviceInfoById`.

### AM_UsbDeviceManager_GetDeviceFilePath
```c
int32_t AM_UsbDeviceManager_GetDeviceFilePath(uint32_t deviceId, char *path);  // 0x003d79f0
```
Resolves a device ID to its filesystem path (e.g., `/dev/da0s1`). Copies up to 0x40 bytes into the output buffer.

### AM_UsbDeviceManager_GetDeviceFile
```c
int32_t AM_UsbDeviceManager_GetDeviceFile(int deviceId, char *outPath, bool includeDisconnecting);  // 0x00408040
```
Lower-level device file path resolution. Verifies the device manager is initialized (`DAT_020b9d58 == 1`), resolves the device ID to a path, and copies up to 0x40 bytes with a forced null terminator at offset 0x3F.

## Mount / Unmount

### AM_RequestUsbMount
```c
int32_t AM_RequestUsbMount(uint32_t deviceId);  // 0x003d9310
```
Mounts a USB device. Internally:
1. Calls `UsbDeviceManager::getDeviceInfo(deviceId)` to get the device path
2. Calls `UsbHandler::requestMount(deviceFilePath, false)` to perform the mount

The mount process handles UFS and FAT/exFAT filesystems, with encryption support for extended storage.

### AM_RequestUsbUnmount
```c
int32_t AM_RequestUsbUnmount(uint32_t deviceId);  // 0x003d9220
```
Unmounts a USB device. Wraps `UsbHandler::requestUnmount(deviceId)`.

### AM_RequestUnmount
```c
// Lambda callback inside AutoMount::requestUnmount(const char *, bool)
void AM_RequestUnmount(uint32_t deviceId, const char *devicePath, long *context);  // 0x003DD770
```
Internal callback invoked during the unmount iteration. Not a public entry point — it's a lambda that `requestUnmount` passes to `UsbDeviceManager::iterateAllDevice()`. Checks the context pointer and delegates to the actual unmount logic.

### AM_UsbMass_IsAlreadyMounted
```c
bool AutoMount::UsbMass::isAlreadyMounted(const char *mountPoint);  // 0x003AB380
```
Checks if a given mount point path is already in use by a USB mass storage device. Iterates through all registered USB devices via `UsbDeviceManager::iterateAllDevice()`, comparing the mount point string against each device's current mount path. Used to prevent duplicate mounts.

## External HDD

The PS5 supports USB drives as "extended storage" for game installation. These drives can be switched between read-write and read-only modes. See also [Disc Handler](disc-handler.md) for BD drive power management (`AM_PowerOnBdDrive`, `AM_PowerOffBdDriveAndUnmountUsb`) which affects USB unmount during power transitions.

### AM_RequestReadWriteModeExternalHdd
```c
int32_t AM_RequestReadWriteModeExternalHdd(uint32_t unknown, uint32_t blockId);  // 0x00403830
```
Switches an external HDD to read-write mode. Acquires the external HDD mutex (`g_externalHdd_mutex`), looks up the block ID in a red-black tree structure, and updates the mode. The block ID system is shared with the mount blocker (`ExternalHddMountBlocker`).

### AM_RequestReadOnlyModeExternalHdd
```c
int32_t AM_RequestReadOnlyModeExternalHdd(uint32_t unknown, uint32_t blockId);  // 0x004039a0
```
Switches an external HDD to read-only mode. Same locking and tree lookup as the read-write variant. Requires that the block ID already exists in the tree (errors if not found).

## Access Control

### AM_AllowUsbMassStorageAccess
```c
int32_t AM_AllowUsbMassStorageAccess(pid_t pid);  // 0x003a7920
```
Grants a process access to USB mass storage. Resolves the PID to an application ID via `_sceApplicationGetAppId()`, then calls the authorization function. Used to gate which applications can read USB drives.

### AM_CheckSystemDefaultUsbMountPoint
```c
int32_t AM_CheckSystemDefaultUsbMountPoint(bool *result);  // 0x003aa653
```
Checks whether the system default USB mount point is configured. The decompilation shows this function hits an error path immediately in the analyzed binary — it may be a stub or the check always fails on retail firmware.

## Key Data Structures

### UsbDeviceInfo2 (0x468 bytes)
```
Offset  Size  Field
0x000   0x80  Device identification (zeroed on init)
0x080   0x20  Device path strings (zeroed on init)
0x1A0   0x08  Unknown (zeroed on init)
0x1A8   0x01  Unknown flag
0x2A8   0x08  Unknown (zeroed on init)
0x2B0   0x01  Unknown flag
0x3B0   0x20  Extended info (zeroed on init)
0x408   0x08  Device handle (-1 on init)
0x410   0x08  Unknown (zeroed on init)
0x418   0x01  Unknown flag
0x458   0x08  Unknown (zeroed on init)
0x460   0x08  Flags (init: 0xffffffff00000000)
```

## Key Globals

| Address | Name | Type | Description |
|---------|------|------|-------------|
| `0x20B9CB8` | `g_externalHdd_mutex` | `ScePthreadMutex` | External HDD operations mutex |
| `0x20F4137` | `g_ddd_usbDebugLogFlag` | `uint8_t` | DDD emulation debug logging flag for USB operations |

## API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_GetUsbDeviceList` | `0x003DA2C0` | List connected USB device IDs |
| `AM_GetUsbSubDeviceList` | `0x003DA3B0` | List sub-devices of a USB device |
| `AM_GetUsbDeviceInfo` | `0x003DA4A0` | Get device info by ID (public) |
| `AM_GetUsbDeviceInfo2` | `0x003D71D0` | Get device info (smaller struct) |
| `AM_GetUsbThroughput` | `0x003DAC50` | Query USB throughput |
| `AM_UsbDeviceManager_GetDeviceInfoById` | `0x0040b820` | Low-level lookup by device ID |
| `AM_UsbDeviceManager_GetDeviceInfoByPath` | `0x0040bc60` | Lookup by device file path |
| `AM_UsbDeviceManager_GetDeviceFilePath` | `0x003D79F0` | Resolve device ID to path |
| `AM_UsbDeviceManager_GetDeviceFile` | `0x00408040` | Low-level device file lookup |
| `AM_RequestUsbMount` | `0x003D9310` | Mount USB device |
| `AM_RequestUsbUnmount` | `0x003D9220` | Unmount USB device |
| `AM_RequestUnmount` | `0x003DD770` | Generic unmount by path |
| `AM_AllowUsbMassStorageAccess` | `0x003A7920` | Grant process USB access |
| `AM_RequestReadWriteModeExternalHdd` | `0x00403830` | Switch external HDD to R/W |
| `AM_RequestReadOnlyModeExternalHdd` | `0x004039a0` | Switch external HDD to R/O |
| `AM_CheckSystemDefaultUsbMountPoint` | `0x003AA653` | Check default mount point |
| `AM_UsbMass_IsAlreadyMounted` | `0x003AB380` | Check if USB mass storage path is already mounted |
