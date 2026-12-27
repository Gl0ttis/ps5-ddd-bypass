# AutoMounter Infrastructure

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20

Supporting subsystems that enable the AutoMounter's core disc and USB functionality: media event handling, event routing, telemetry, IPC, synchronization, and directory mapping.

---

## Top-Level Initialization

### AM_Init (`0x003A35C0`)

The top-level AutoMounter initialization function. Called during SceShellCore startup, it orchestrates the initialization of all subsystems: MelUtil, EventSorter, DiscHandler, M2Handler, USB device manager, directory map manager, and IPC handlers. This is the single entry point that brings the entire AutoMounter online.

---

## MelUtil — Media Event Listener

`sceAutomounterMelUtil` bridges the kernel media event system to the AutoMounter. It registers callbacks for disc and storage events, translates kernel event IDs into AutoMounter actions, and tracks disc/ejection state.

### Initialization

```c
int32_t AM_MelUtil_Initialize(void);  // 0x0039ea40
```
Initializes the MelUtil subsystem:
- Sets the initialized flag (`g_mel_initialized = 1`)
- Creates the MelUtil mutex (`"SceAutoMountMelUtilMx"`)
- Zeroes callback registration slots
- Verifies disc event registration if DDD is configured

```c
int32_t AM_MelUtil_Finalize(void);           // 0x0039f0d0
int32_t AM_MelUtil_FinalizeForAutoMounter(void);  // 0x0039f070
```
Teardown — unregisters all callbacks and releases the mutex.

### Event Callbacks

MelUtil registers callbacks for different media event types. Each callback receives an event parameter array from the kernel.

| Callback | Address | Trigger |
|----------|---------|---------|
| `AM_MelUtil_CallbackMountAll` | `0x0039D110` | Disc mounted (any type) |
| `AM_MelUtil_CallbackInsertionAll` | — | Disc inserted (insertion event) |
| `AM_MelUtil_CallbackEjectionAll` | `0x0039DBE0` | Disc ejected |
| `AM_MelUtil_RemountWithCrcIgnore` | `0x0039D360` | Retry mount with CRC ignore for damaged discs |
| `AM_MelUtil_CallbackMediaTypeDetectUnspecified` | `0x0039d960` | Media type detected |
| `AM_MelUtil_CallbackMediaTypeClearAll` | `0x0039da40` | Media type cleared |
| `AM_MelUtil_CallbackExtStorageMount` | `0x0039ec10` | External storage mounted |
| `AM_MelUtil_CallbackExtStorageUnmount` | `0x0039ede0` | External storage unmounted |

#### CallbackMountAll

The main mount callback handles these event IDs (from the first parameter):
- `0x310001` — BD-ROM mount
- `0x310002` — BD-R/RE mount
- `0x310005` — CD mount (checks for `/dev/cd` prefix, sets `g_mel_cdMountCallbackSlot = 1`)
- `0x310003`, `0x310004`, `0x310006` — Other disc types

It reads the media type from offset `0x44` of the event's device info and classifies it as audio (2), video (3), or data.

#### CallbackEjectionAll

Handles two event types:
- `0x340001` — Ejection started: sets ejection flag (`g_mel_ejectionInProgress = 1`), clears mount pending
- `0x340002` — Ejection complete: clears ejection flag, posts disc processing state

### Callback Registration

Each event type has register/unregister pairs:

| Register | Unregister | Event |
|----------|------------|-------|
| `AM_MelUtil_RegisterDiscMountCallback` | `AM_MelUtil_UnregisterDiscMountCallback` | Disc mount |
| `AM_MelUtil_RegisterDiscUnmountCallback` | `AM_MelUtil_UnregisterDiscUnmountCallback` | Disc unmount |
| `AM_MelUtil_RegisterDiscInsertionCallback` | `AM_MelUtil_UnregisterDiscInsertionCallback` | Disc insertion |
| `AM_MelUtil_RegisterDiscEjectionCallback` | `AM_MelUtil_UnregisterDiscEjectionCallback` | Disc ejection |
| `AM_MelUtil_RegisterExtStorageMountCallback` | `AM_MelUtil_UnregisterExtStorageMountCallback` | Ext storage mount |
| `AM_MelUtil_RegisterExtStorageUnmountCallback` | `AM_MelUtil_UnregisterExtStorageUnmountCallback` | Ext storage unmount |
| `AM_MelUtil_RegisterExtStorageDetectFinishCallback` | — | Ext storage detect done |
| — | `AM_MelUtil_UnregisterUsbStorageMountCallback` | USB storage mount |
| `AM_MelUtil_RegisterUsbStorageUnmountCallback` | `AM_MelUtil_UnregisterUsbStorageUnmountCallback` | USB storage unmount |

### External Storage & HDD ID

```c
int32_t AM_MelUtil_GetExtStorageDeviceInfo(uint32_t deviceId, uint64_t *hddId);  // 0x003A0D20
```
Retrieves the unique hardware ID of an external storage device. Delegates to `ReadHddId`.

```c
int32_t AM_MelUtil_ReadHddId(uint32_t deviceId, uint64_t *hddId);  // 0x003A0DA0
```
Reads the HDD ID from the USB device info structure. Calls `AM_GetUsbDeviceInfo` to get the full device info, validates the device is mounted and not in error state, then extracts the hardware ID.

```c
int32_t AM_MelUtil_RequestExtStorageUnmount(uint32_t deviceId);  // 0x003A0F30
```
Requests unmount of an external storage device. Sets `g_mel_extStorageUnmountInProgress = 1` during the operation (unmount-in-progress flag), delegates to `AM_RequestUsbUnmount`, then clears the flag. Returns `0x80F40002` if `deviceId` is 0.

### Disc Status Queries

```c
int32_t AM_MelUtil_GetDiscStatus(int *mediaType, bool *isMounting);  // 0x003a0620
```
Comprehensive disc status query. Calls `AM_GetDeviceStatus("/dev/cd", ...)` to get the raw device state, then:
- Logs `discMediaType` and `discFsType` to telemetry
- Handles error codes: `0x80f40058` (mount blocked), `0x80f4005b` (not found)
- If mounted: classifies media type (audio/video/data) via `RemountWithCrcIgnore`
- Populates `isMounting` flag when device is in mounting state (`0x80f4005c`)

```c
int32_t AM_MelUtil_GetDiscStatusPolling(int *mediaType, int timeoutMs);  // 0x0039fe20
```
Polls for disc status with telemetry. More complex than `GetDiscStatus`:
1. Initializes a disc mount statistics telemetry session
2. Checks `AM_DiscHandler_DddIsSupported()` and records it as `isDddEnabled`
3. Reads the BD drive chucking state via `sceKernelIccGetBDDriveChuckingState`
4. Loops calling `AM_MelUtil_GetDiscStatus()` with 200ms (`sceKernelUsleep(200000)`) sleeps until the disc status stabilizes
5. If a mounting-in-progress condition and a timing constraint apply, waits up to `timeoutMs` before retrying
6. Records disc insertion state, disc type, and error codes to telemetry
7. Sends or terminates the telemetry session based on whether the chucking state changed during polling

### Stamp Manager

The M2 Stamp Manager tracks M.2 SSD insertion/removal events for telemetry.

| Function | Address | Description |
|----------|---------|-------------|
| `AM_MelUtil_StampManager_ReadStampFromFile` | `0x003a26c0` | Load stamp data from file |
| `AM_MelUtil_StampManager_WriteStamp` | `0x003a29c0` | Write stamp to file |
| `AM_MelUtil_StampManager_Finalize` | `0x003a28f0` | Clean up stamp manager |

---

## EventSorter — Event Routing

The EventSorter (`sceAutoMounter::EventSorterComponents`) is an asynchronous event dispatch system. It maintains a reference-counted sorter, a callback registry, and a job queue for delivering events to registered listeners on worker threads.

### Core Architecture

1. **EventSorter** — the main dispatcher; tracks registered callbacks and routes events
2. **CallbackInfoList** — registry of callbacks keyed by event ID
3. **JobQueue** — thread-safe work queue; worker threads pick up and execute callback invocations
4. **JobWorker** — thread pool that processes queued jobs

### Key Functions

```c
int32_t AM_EventSorter_CheckStatusAndIncRefCount(int *sorter);  // 0x003ce600
```
Atomically increments the reference count after verifying the sorter is in a valid state (magic = `0xCAFE9998`). Used before posting events to prevent the sorter from being torn down mid-dispatch.

```c
int32_t AM_EventSorter_DecRefCount(int *sorter);  // 0x003ce860
```
Decrements the reference count. When it reaches zero, the sorter can be finalized.

```c
int32_t AM_EventSorter_PostEvent(long sorter, uint32_t eventId, void *data);  // 0x003d0270
```
Posts an event for delivery:
1. Increments reference count
2. Looks up all callbacks registered for `eventId` in the `CallbackInfoList`
3. For each matching callback: copies event-specific data, creates a `Job` object
4. Posts each job to the `JobQueue` for async delivery
5. Decrements reference count
6. Cleans up temporary callback list

```c
int32_t AM_EventSorter_Terminate(void *sorter);  // 0x003cf880
```
Shuts down the event sorter and its job queue.

```c
int32_t AM_EventSorter_ConfigCallback(int32_t eventId, bool enable);  // 0x003cfa10
```
Enables or disables callbacks for a specific event ID.

### Event Manager (Higher-Level)

```c
int32_t AM_EventManager_RegisterCallback(
    uint32_t eventMask, CallbackFunc func, ScePthreadAttr *attr,
    const char *threadName, void *userData, size_t dataSize, bool flag
);  // 0x003d4db0
```
Registers a callback for the given event mask. If a thread name is provided, the callback runs on its own thread.

```c
int32_t AM_EventManager_NotifyEvent(uint32_t eventId, ...);  // 0x003d5810
```
Fires an event through the event manager's registered callback list.

### API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_EventSorter_CheckStatusAndIncRefCount` | `0x003ce600` | Inc refcount (thread-safe) |
| `AM_EventSorter_DecRefCount` | `0x003ce860` | Dec refcount |
| `AM_EventSorter_PostEvent` | `0x003d0270` | Post event for async delivery |
| `AM_EventSorter_Terminate` | `0x003cf880` | Shut down sorter |
| `AM_EventSorter_Finalize` | `0x003cef20` | Finalize sorter resources |
| `AM_EventSorter_ConfigCallback` | `0x003cfa10` | Enable/disable event callbacks |
| `AM_EventSorter_UniversalCallback` | `0x003d01e0` | Generic callback wrapper |
| `AM_EventSorter_UnregisterCallback` | `0x003d1750` | Remove a callback |
| `AM_EventSorter_SuspendWorker` | `0x003d1e00` | Pause worker threads |
| `AM_JobQueue_PostJob` | `0x003d0c00` | Enqueue a job |
| `AM_JobQueue_Finalize` | `0x003cf520` | Shut down job queue |
| `AM_JobQueue_SuspendWorker` | `0x003d1f70` | Pause job workers |
| `AM_CallbackInfoList__terminate` | `0x003d24a0` | Tear down callback list |
| `AM_CallbackInfo_DeepCopy` | `0x003d4940` | Clone a callback entry |
| `AM_EventManager_RegisterCallback` | `0x003d4db0` | Register event callback |
| `AM_EventManager_UnregisterCallback` | `0x003d5270` | Unregister event callback |
| `AM_EventManager_NotifyEvent` | `0x003d5810` | Fire event to listeners |
| `AM_EventManager__constructNotifyList` | `0x003D55A0` | Build temporary list of callbacks for an event |
| `AM_JobQueue__waitCv` | `0x003D2B80` | Wait on job queue condition variable |
| `AM_JobQueue__signalCv` | `0x003D2C60` | Signal job queue condition variable |
| `AM_JobQueue__terminateResources` | `0x003D2A70` | Clean up job queue mutex and CV |
| `AM__allocateAndCopy` | `0x003CFC80` | Allocate and register callback (CallbackInfoList) |
| `AM_CallbackInfoList__overwriteExistingEntry` | `0x003D25F0` | Update existing callback registration |
| `AM_EventSorterTerminate` | `0x003D3D10` | Public wrapper: terminate event sorter |
| `AM_EventSorterUnregisterCallback` | `0x003D3FA0` | Public wrapper: unregister callback |
| `AM_EventSorterSuspendWorker` | `0x003D41E0` | Public wrapper: suspend workers |

### Public Wrappers

These are top-level convenience wrappers that handle reference counting and cleanup:

```c
int32_t AM_EventSorterTerminate(long eventSorter);  // 0x003D3D10
```
Full teardown sequence: calls `AM_EventSorter_Finalize()`, then `AM_EventSorter_Terminate()`, releases the shared pointer, and frees the 0x40-byte sorter object.

```c
int32_t AM_EventSorterUnregisterCallback(long eventSorter, uint32_t eventId);  // 0x003D3FA0
```
Unregisters all callbacks for the given event ID via the internal `AM_EventSorter_UnregisterCallback`.

```c
int32_t AM_EventSorterSuspendWorker(long eventSorter);  // 0x003D41E0
```
Suspends worker threads via the internal `AM_EventSorter_SuspendWorker`.

---

## Logger — Telemetry

`AutoMounterLogger::SystemLogger2` sends telemetry data to Sony's backend for DDD connection events, disc mount statistics, and USB storage activity.

### DDD Telemetry

| Function | Address | Description |
|----------|---------|-------------|
| `AM_Logger_SystemLogger2_SetDddFirmwareVersion` | `0x0037f2c0` | Record DDD firmware version string |
| `AM_Logger_SystemLogger2_SceSendTelemetryDddConnectionStatus` | `0x0037f610` | Send DDD connection status event |
| `AM_Logger_SystemLogger2_DddEventPairingInitialize` | `0x00381490` | Initialize pairing telemetry session |
| `AM_Logger_SystemLogger2_DddEventPairingTerminate` | `0x00381570` | End pairing telemetry session |
| `AM_Logger_SystemLogger2_DddEventPairingSendTelemetry` | `0x003815f0` | Send pairing result event |
| `AM_Logger_SystemLogger2_DddEventPairingSetTypeString` | `0x00381a10` | Set string field in pairing event |
| `AM_Logger_SystemLogger2_DddEventPairingSetTypeInt` | `0x00381b70` | Set integer field in pairing event |
| `AM_Logger_SystemLogger2_DddEventPairingSetTypeBool` | `0x00381e50` | Set boolean field in pairing event |
| `AM_Logger_SystemLogger2_DddInfo_SetCertData` | `0x00382410` | Set certificate data for DDD |

### Disc Mount Telemetry

| Function | Address | Description |
|----------|---------|-------------|
| `AM_Logger_SystemLogger2_DiscMountStatisticsInitialize` | `0x0037ffe0` | Start disc mount stats session |
| `AM_Logger_SystemLogger2_DiscMountStatisticsTerminate` | `0x00380110` | End disc mount stats session |
| `AM_Logger_SystemLogger2_DiscMountStatisticsSendTelemetry` | `0x00380190` | Send disc mount stats |
| `AM_Logger_SystemLogger2_DiscMountStatisticsSetTypeString` | `0x00380370` | Set string field in mount stats |
| `AM_Logger_SystemLogger2_DiscMountStatisticsSetTypeBool` | `0x00380880` | Set boolean field in mount stats |

### Other Telemetry

| Function | Address | Description |
|----------|---------|-------------|
| `AM_Logger_SystemLogger2_SendEventCacheData` | `0x003828f0` | Send cached event data |
| `AM_Logger_SystemLogger2_SendEventShellCoreCacheData` | `0x00396850` | Send ShellCore cache data |
| `AM_Logger_SystemLogger2_GetUfsStorageNum` | `0x0039c580` | Count UFS storage devices |
| `AM_Logger_SystemLogger2_SendUsbMassStorageMount` | `0x0039c860` | Log USB mount event |
| `AM_SetTelemetryErrorMessage` | `0x003cd210` | Set error message for telemetry (19 xrefs) |

---

## IPC — Inter-Process Communication

The AutoMounter exposes functionality to SceShellUI and other processes via IPMI (Inter-Process Message Interface). The IPC layer in SceShellCore handles incoming requests and dispatches to the appropriate AutoMounter function.

### Key Functions

```c
void AM_Ipc_CheckDddBootSequenceHandler(void);  // 0x017cbdf0
```
Handles the `checkDddConnectionStatusInShellUIBootSequence` IPC call from SceShellUI during boot. Simply delegates to `AM_CheckDddConnectionWrapper()`.

```c
void *AM_Ipc_DddPairingCancelWorker(void);  // 0x017cc790
```
Worker thread for DDD pairing cancellation. Called via `AsyncRpcManagerForServer`:
1. Retrieves RPC parameters from the async manager
2. Calls `AM_ShutdownDddWrapper()` with the execution factor
3. Calls `AM_Ipc_EndDddPairingCancel()` to complete the RPC

```c
void AM_Ipc_EndDddPairingCancel(
    IPMI::Session *session, uint32_t ticket, uint32_t result, int32_t *cancelResult
);  // 0x017cf500
```
Completes the DDD pairing cancel RPC by calling the session's response method (virtual call at vtable+0x38) with method ID `0x30046`.

---

## Utilities

### CondVarUtil — Condition Variable Helper

A wrapper around POSIX condition variables (`pthread_cond_t` + `pthread_mutex_t`) used throughout the AutoMounter for thread synchronization.

```c
int32_t AM_CondVarUtil_Init(CondVarUtil *cvu, const char *name);  // 0x003ab6e0
```
Initializes a condition variable with named mutex and condvar. The mutex name is prefixed with `"SceAutoMountUMx"` and the condvar with `"SceAutoMountUCv"`, with the caller's name appended.

| Function | Address | Description |
|----------|---------|-------------|
| `AM_CondVarUtil_Init` | `0x003AB6E0` | Initialize mutex + condvar |
| `AM_CondVarUtil_Lock` | `0x003AB950` | Acquire mutex |
| `AM_CondVarUtil_Unlock` | `0x003ABC30` | Release mutex |
| `AM_CondVarUtil_Wait` | `0x003ABB30` | Wait on condvar (with timeout) |
| `AM_CondVarUtil_Signal` | `0x003ABCC0` | Signal condvar |
| `AM_CondVarUtil_Term` | `0x003ABD50` | Destroy mutex + condvar |

### DirectoryMapManager — Sandbox Mapping

Manages directory mappings that give sandboxed applications access to specific mount points.

| Function | Address | Description |
|----------|---------|-------------|
| `AM_DirectoryMapManager_LockAndMapDirectory` | `0x003B41D0` | Map a directory into a process |
| `AM_DirectoryMapManager_CheckStatus` | `0x003B4820` | Verify manager state |
| `AM_DirectoryMapManager_UnlockDirectory` | `0x003B52F0` | Unmap a directory |
| `AM_DirectoryMapManager_AddLock` | `0x003B5500` | Add a directory lock entry |
| `AM_DirectoryMapManager_RemoveLock` | `0x003B5980` | Remove a directory lock |
| `AM_DirectoryMapManager_UnlockDirectoryAnyByDevice` | `0x003B6160` | Unmap all dirs for a device |
| `AM_DirectoryMapManager_RemoveLockAnyByDevice` | `0x003B6400` | Remove all locks for a device |
| `AM_DirectoryMapManager_GetMountPointForProcess` | `0x003B6830` | Get process mount point |
| `AM_DirectoryMapManager_SetFakeUsbMapLockForDebug` | `0x003B6B50` | Debug: fake USB mapping |
| `AM_DirectoryMapManager_ClearFakeUsbMapLockForDebug` | `0x003B6D50` | Debug: clear fake mapping |
| `AM_DirectoryLockEntry_AddPid` | `0x003B7230` | Add a PID to a directory lock entry |

### PsmEventNotifier — Platform Status Monitor

Reports storage events to the PSM (Platform Status Monitor) framework for UI notifications.

| Function | Address | Description |
|----------|---------|-------------|
| `AM_PsmEventNotifier_Callback_mount` | `0x00401500` | Notify PSM of mount |
| `AM_PsmEventNotifier_Callback_unmount` | `0x00401b40` | Notify PSM of unmount |
| `AM_PsmEventNotifier_Callback_connection` | `0x00401ee0` | Notify PSM of device connection |
| `AM_PsmEventNotifier_Enable` | `0x004022d0` | Enable PSM notifications |
| `AM_PsmEventNotifier_Disable` | `0x004023f0` | Disable PSM notifications |

---

## Directory Mapping

The AutoMounter provides directory mapping for sandboxed applications, allowing processes to access USB storage through mapped mount points. This includes path resolution, directory creation, and null-filesystem mounts for sandbox isolation.

### Core Mapping API

```c
int32_t AM_RequestMap(
    uint32_t usbDeviceId, const char *directory, pid_t pid,
    const char *mountPoint, int lockType, uint64_t optionFlags,
    uint64_t *additionalFeatureFlags, const void *debugData, size_t debugDataSize
);  // 0x003A8770
```
Maps a USB storage directory into a process's sandbox. This is the main entry point for directory mapping:
1. Gets device info via `AM_UsbDeviceManager_GetDeviceInfoById`
2. Validates the directory path (max 128 chars)
3. Stores debug data for diagnostics
4. If `lockType == 1`, sets the read-only flag in `optionFlags`
5. Resolves the device file and canonical path
6. Checks process budget (app type) and USB access permissions via `sceProcessStarter::CheckUsbAccessDir`
7. Delegates to `LockAndMapDirectory` for the actual nullfs mount

```c
int32_t AM_RequestUnmap(
    uint32_t usbDeviceId, const char *directory, pid_t pid,
    const void *debugData, size_t debugDataSize
);  // 0x003A90F0
```
Unmaps a directory from a process's sandbox. Resolves the device file and canonical path, calls `AM_UnmapDirectory` to perform the nullfs unmount, then `unlockDirectory` to release the lock.

```c
void AM_RequestUnmapAll(const char *device);  // 0x003A6E70
```
Unmaps all directories for a device. Iterates by calling `unlockDirectoryAnyByDevice` in a loop, performing `AM_NullFsUnmount` for each mapping until none remain.

```c
int32_t AM_UnmapDirectory(const char *device, const char *directory, pid_t pid);  // 0x003A8520
```
Low-level unmap: resolves the mount point for the process via `getMountPointForProcess`, then calls `AM_NullFsUnmount` to tear down the nullfs mount.

```c
int32_t AM_NullFsUnmount(pid_t pid, const char *mountPoint);  // 0x003A8650
```
Performs the actual nullfs unmount. Resolves the process's app ID, then calls the kernel unmount function.

### Path Utilities

```c
int32_t AM_GetCanonicalPath(const char *input, char *output);  // 0x003A8FA0
```
Canonicalizes a filesystem path: lowercases all ASCII characters, collapses consecutive `/` separators, rejects paths containing `..` (directory traversal), and enforces that paths start with `/`. Output is capped at 127 characters.

```c
int32_t AM_MakeSrcPath(const char *device, const char *directory, char *result);  // 0x003A82E0
```
Constructs the source path by concatenating the device's mount point with the directory path. Gets the mount point via `getMountPoint(device)`, appends the directory, and copies the result (max 127 chars).

```c
int32_t AM_GetTargetPath(uint32_t deviceId, const char *path, std::string &result);  // 0x003A9A90
```
Builds the full target path for a process. Validates the path (rejects `..` traversal, requires leading `/`), gets the ShellCore mount point via `AM_GetMountPointOfShellCore`, and concatenates it with the input path.

```c
int32_t AM_GetMountPointOfShellCore(uint32_t usbDeviceId, char *mountPoint);  // 0x003A9520
```
Gets the mount point as seen by SceShellCore for a USB device. Resolves the device file, then gets the mount point (max 127 chars).

```c
int32_t AM_MakeDirRecursive(const char *path);  // 0x003A7C10
```
Creates a directory path recursively (like `mkdir -p`). Walks the path component by component, creating each intermediate directory with mode `0x1FF` (rwxrwxrwx). Strips trailing `/`.

```c
int32_t AM_CheckDirectory(
    const char *device, const char *directory, const char *mountPoint,
    uint32_t optionFlags, int lockType, bool fakeSystemBudget,
    pid_t pid, uint64_t *additionalFeatures, const char *originalDirectory
);  // 0x003A7DB0
```
Validates and prepares a directory for mapping. Builds the source path, checks if it exists (creating it if `lockType == 1` and option flag `0x10` is set, or via `mkdir` if option flag `0x2` is set). Checks write protection status, then performs the nullfs mount.

```c
bool AM_IsExist(uint32_t usbDeviceId, const char *path, bool *isDirectory);  // 0x003A93A0
```
Checks whether a path exists on a USB device. Resolves the full source path, calls `stat()`, and optionally reports whether the path is a directory (checks `st_mode` for `S_IFDIR`). Returns `false` with no error if the file simply doesn't exist (`ENOENT`).

### Event Notifications

```c
int32_t AM_NotifyUnlock(const char *device, const char *mountPoint);  // 0x003A79E0
```
Sends an unlock notification event (`0x370000`) when a directory mapping is released. Gets the device ID, copies the device path and mount point into the event structure.

```c
int32_t AM_NotifyMapUnavailable(pid_t pid, const char *device, const char *directory);  // 0x003A7AF0
```
Sends a map-unavailable notification event (`0x380000`) when a mapped directory becomes inaccessible (e.g., USB device removed while mapped).

### Debug

```c
void AM_StoreDebugData(const int *data, size_t dataSize, pid_t *pid);  // 0x003A8E50
```
Extracts debug information from an `SceUsbStorageDebugData` structure. Requires `dataSize == 8` (asserts otherwise). Reads `data[0]` as a type field:
- Type 1: copies `data[1]` into `*pid` (extracts a process ID)
- Type 2: logs a MSG (sets a flag via the caller)
- Type 3: logs a MSG (sets a different flag via the caller)

### Directory Mapping API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_RequestMap` | `0x003A8770` | Map USB directory into process sandbox |
| `AM_RequestUnmap` | `0x003A90F0` | Unmap directory from process sandbox |
| `AM_RequestUnmapAll` | `0x003A6E70` | Unmap all directories for a device |
| `AM_UnmapDirectory` | `0x003A8520` | Low-level nullfs unmap |
| `AM_NullFsUnmount` | `0x003A8650` | Perform nullfs unmount by app ID |
| `AM_GetCanonicalPath` | `0x003A8FA0` | Canonicalize path (lowercase, collapse /) |
| `AM_MakeSrcPath` | `0x003A82E0` | Build source path (mountpoint + directory) |
| `AM_GetTargetPath` | `0x003A9A90` | Build target path for process |
| `AM_GetMountPointOfShellCore` | `0x003A9520` | Get ShellCore's mount point for device |
| `AM_MakeDirRecursive` | `0x003A7C10` | Create directory path recursively |
| `AM_CheckDirectory` | `0x003A7DB0` | Validate and prepare directory for mapping |
| `AM_IsExist` | `0x003A93A0` | Check if path exists on USB device |
| `AM_NotifyUnlock` | `0x003A79E0` | Send unlock notification (event `0x370000`) |
| `AM_NotifyMapUnavailable` | `0x003A7AF0` | Send map-unavailable notification (`0x380000`) |
| `AM_StoreDebugData` | `0x003A8E50` | Extract debug data from USB storage debug struct |

---

## Getdents — Directory Enumeration

The getdents API provides a sandboxed directory listing interface. It opens a directory, reads all entries into a buffer, and allows the caller to copy entries out in pages. Access is tracked per-process via the `appIdManager`.

```c
int32_t AM_GetdentsOpen(pid_t pid, uint32_t deviceId, const char *dirPath, int *fd, size_t *size);  // 0x003A9D50
```
Opens a directory for enumeration:
1. Gets device info, checks the device isn't in error state
2. Resolves the full target path via `AM_GetTargetPath`
3. Opens the directory with `sceKernelOpen`
4. Gets the directory size via `sceKernelFstat`
5. Registers the file descriptor with `appIdManagerSetFd` for access tracking

```c
int32_t AM_GetdentsReadInit(pid_t pid, int fd, size_t bufSize);  // 0x003AA0D0
```
Reads all directory entries into an internal buffer:
1. Validates buffer size (must be between `0x10001` and `0xFFFF0000`)
2. Verifies the fd is registered for this process
3. Checks no existing buffer exists (`numOfDentsBuf == 0`)
4. Allocates a buffer, calls `sceKernelGetdents` to read entries
5. Stores the buffer via `appIdManagerSetDentsBuf`
6. Frees the temporary allocation

```c
int32_t AM_GetdentsReadCopy(pid_t pid, int fd, char *buf, size_t bufSize, size_t *readSize);  // 0x003AA410
```
Copies directory entries from the internal buffer to the caller's buffer via `appIdManagerReadDentsBuf`. Validates that both `buf` and `readSize` are non-null.

```c
int32_t AM_GetdentsClose(pid_t pid, int fd);  // 0x003AA560
```
Closes a directory enumeration session:
1. Frees the internal dents buffer
2. Unregisters the fd from the app ID manager
3. Closes the kernel fd via `sceKernelClose`

### Getdents API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_GetdentsOpen` | `0x003A9D50` | Open directory, get fd and size |
| `AM_GetdentsReadInit` | `0x003AA0D0` | Read all entries into internal buffer |
| `AM_GetdentsReadCopy` | `0x003AA410` | Copy entries from buffer to caller |
| `AM_GetdentsClose` | `0x003AA560` | Close fd and free buffer |
| `AM_CheckSystemDefaultUsbMountPoint` | `0x003AA653` | Check if path is a default USB mount point |

---

## Thunks

Several AutoMounter functions have thunk (trampoline) variants — small stubs that simply `JMP` to the real implementation. These exist for indirect call targets or vtable entries.

| Thunk | Address | Targets |
|-------|---------|---------|
| `AM_PowerOnBdDrive_Thunk` | `0x003C36F0` | → `AM_PowerOnBdDrive` (`0x003C3290`) |
| `AM_PowerOffBdDriveAndUnmountUsb_Thunk` | `0x003C3700` | → `AM_PowerOffBdDriveAndUnmountUsb` (`0x003C2900`) |
| `AM_DiscHandler_RequestChangeLayer_Thunk` | `0x003C3780` | → `AM_DiscHandler_RequestChangeLayer` (`0x003BDD00`) |

## Key Globals

| Address | Name | Type | Description |
|---------|------|------|-------------|
| `0x209366A` | `g_mel_initialized` | `uint8_t` | MelUtil initialization flag |
| `0x2093610` | `g_mel_cdMountCallbackSlot` | `uint64_t` | CD mount callback registration slot |
| `0x2093640` | `g_mel_ejectionInProgress` | `uint8_t` | Ejection-in-progress flag |
| `0x2093681` | `g_mel_extStorageUnmountInProgress` | `uint8_t` | External storage unmount-in-progress flag |
| `0x20B9C1C` | `g_promoterBdvd_initState` | `int32_t` | PromoterBdvd initialization state (0=idle, 1=processing, 2=done) |
