# AutoMounter DiscHandler

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20  
> Namespace: `_AutoMounter::DiscHandler`  
> Address range: `0x003AF2F0`–`0x003C1A00`

## Overview

The DiscHandler is the subsystem within SceShellCore's AutoMounter responsible for managing the Blu-ray disc drive. It handles:

- **Disc detection** — identifying the media type when a disc is inserted (`/dev/cd0` for BD, `/dev/cd1` for secondary)
- **Filesystem mounting** — mounting cd9660 or udf2 filesystems at `/mnt/disc`
- **DDD gating** — enforcing the Detachable Disc Drive (DDD) pairing requirement before allowing mounts
- **Event notifications** — broadcasting disc insert, eject, mount, and unmount events to other system components via event IDs
- **Auth token management** — cancelling PSN access tokens and PFAuth console tokens used during disc authentication

The DiscHandler works in concert with the [DDD Pairing](ddd-pairing.md) subsystem. On consoles with a detachable BD drive, the DDD pairing check gates every mount request. The pairing flow must succeed (or be bypassed) before `g_ddd_discMountAllowed` is set and `requestMount` can proceed. See [DDD Pairing](ddd-pairing.md) for the full pairing flow and bypass mechanism.

## Initialization

### `AM_DiscHandler_Init` — `0x003BC8C0`

```c
int32_t AM_DiscHandler_Init(void)
```

Sets up the disc device infrastructure:

1. Allocates a linked list of disc device entries for `/dev/cd0` and `/dev/cd1`
2. Initializes a per-device mutex (`SceAutoMountDiscMx`) for each entry
3. Calls `DiscDeviceManager::initDiscDeviceManager()` to register the device list
4. If DDD flags `g_ddd_connectionStatusFlag1` or `g_ddd_connectionStatusFlag2` are set, reads the DDD connection status from the registry key `0xDE020300` via `sceRegMgrGetInt`

Returns `0` on success.

## Disc Mounting Flow

### Step 1: Mount Request

#### `AM_DiscHandler_RequestMount` — `0x003BCC90`

```c
int32_t requestMount(const char *deviceFilePath)
```

The core mount entry point. Called when a disc is inserted and the AutoMounter is ready to try mounting it. This is the function that the ps5-ddd-bypass payload must unblock.

**Flow:**

1. **DDD gate check** — if `AM_DiscHandler_DddIsSupported()` returns true (console has a DDD):
   - Calls `AM_DiscHandler_DddCheckAvailable()` to verify drive hardware is online
   - Checks `g_ddd_discMountAllowed` (`0x020A4494`): if zero, returns error `0x80f40058` ("Disc mount blocked!")
2. **Device lookup** — resolves `deviceFilePath` to a `DiscDeviceInfoInternal` struct, acquires its lock
3. **Media type detection** — branches on device path:
   - `/dev/cd0` → calls `AM_DiscHandler_MediaTypeDetectCd0()` (uses OpticalDisc driver)
   - `/dev/cd1` → calls `AM_OpticalDisc_Mediadetectmain()` directly
   - Other → returns error `0x80F40002`
4. **Notification** — calls `AM_DiscHandler_NotifyMediaTypeDetect()` to broadcast the detected media type
5. **CAM test** — if mediaType is `0xFFFF` (unknown), runs `AM_OpticalDisc_Camtest_exec_sie_save_log()`
6. **Disc registration** — for PS4/PS5 disc types (mediaType `0xFF70`, `0xFF71`, `0xFF80`, `0xFF90`), clears `g_ddd_discRegistered` and calls `registerDisc()`
7. **Filesystem mount** — calls `AM_DiscHandler_FsMountCdrom()` which mounts at `/mnt/disc`
8. **Post-mount notification** — calls `AM_DiscHandler_NotifyMount()` to broadcast the mount event

### Step 2: Media Type Detection

#### `AM_DiscHandler_MediaTypeDetectCd0` — `0x003BC500`

```c
int32_t mediaTypeDetectCd0(int *mediaType, uint64_t *additionalFeatures,
                           uint32_t *formatInfo, AutoMount::HybridInfo **hybridInfo)
```

Detects the media type of a disc in the primary BD drive (`/dev/cd0`):

1. Calls `AM_OpticalDisc_Mediadetectmain("cd0", ...)` which issues SCSI commands to the drive
2. For disc types that support it (BD-ROM video, PS4/PS5 game), calls `AM_OpticalDisc_SetSpeed()` to set the read speed
3. For other types (CD, DVD, unknown), sets format info to `0x10`
4. Returns the detected media type, additional features flags, and optional hybrid layer info

**Known media type values:**

| Value | Type |
|-------|------|
| `0x08`–`0x0A` | CD-ROM / CD-R / CD-RW |
| `0x10`–`0x16` | DVD-ROM / DVD±R/RW variants |
| `0x1A`–`0x1B` | DVD-RAM |
| `0x2A`–`0x2B` | BD-RE / BD-R |
| `0x40`–`0x43` | BD-ROM (video Blu-ray variants) |
| `0xFF50` | PS2 disc |
| `0xFF60` | PS3 disc (BD) |
| `0xFF61` | PS3 disc (hybrid?) |
| `0xFF70` | PS4 disc |
| `0xFF71` | PS3 game disc |
| `0xFF80` | PS5 disc |
| `0xFF90` | PS5 disc (secondary type) |
| `0xFFFF` | Unknown / detection failed |
| `0xFFFE` | Drive returned invalid media type |

### Step 3: Filesystem Mount

#### `AM_DiscHandler_FsMountCdrom` — `0x003BBF80`

```c
int32_t fsMountCdrom(const char *deviceFilePath, int mediaType, uint64_t additionalFeatures,
                     int formatOverride, const char *mountPoint,
                     int *outFsType, const char **outMountPoint)
```

Orchestrates the actual filesystem mount:

1. Creates `/mnt/disc` directory if it doesn't exist (`sceKernelMkdir("/mnt/disc", 0x1FF)`)
2. If `mountPoint` is NULL, defaults to `/mnt/disc`
3. Chooses filesystem based on media type:
   - **cd9660**: CD-ROM types, PS2 discs (`0xFF90`), and certain legacy formats
   - **udf2**: BD-ROM, DVD, PS3/PS4/PS5 discs, and most modern formats
4. If `formatOverride` is specified (1=cd9660, 2=udf2), uses that directly
5. Returns the filesystem type used and final mount point through output parameters

#### `AM_DiscHandler_MountCd9660` — `0x003B88C0`

```c
int32_t mountCd9660(const char *mountPoint, const char *devicePath)
```

Low-level cd9660 mount. Builds a `nmount()` argument list with `fstype=cd9660`, `fspath=<mountPoint>`, `from=<devicePath>`, and an error message buffer. Returns `0` on success, `0x80F40001` on malloc failure.

#### `AM_DiscHandler_MountUdf2` — `0x003B8A40`

```c
int32_t mountUdf2(const char *mountPoint, const char *devicePath, bool ignoreCrc)
```

Low-level udf2 mount. Similar to `mountCd9660` but for the UDF filesystem. Optionally adds an `ignore_crc` flag to the mount arguments when `ignoreCrc` is true (used for scratched/damaged discs after a CRC retry).

#### `AM_DiscHandler_FsUnmountCdrom` — `0x003BC460`

```c
int32_t fsUnmountCdrom(const char *mountPoint)
```

Unmounts a disc filesystem. Sleeps 1 second first (allows pending I/O to drain), then calls the kernel unmount syscall. Logs success or failure.

## Disc Unmounting and Ejection

### `AM_DiscHandler_RequestUnmount` — `0x003BD6A0`

```c
int32_t requestUnmount(const char *deviceFilePath, bool requestEjection, bool isMediaRemoval)
```

Handles disc removal or user-initiated eject:

1. Looks up the device info and acquires the lock
2. Saves current state (mount point, media type, additional features)
3. Resets device state: clears mount status, media type, mount point
4. If the disc was mounted (`mountState == 1`):
   - Calls `AM_DiscHandler_NotifyUnmount()` to broadcast unmount event
   - Sleeps 1 second, then calls the unmount syscall
5. If `requestEjection` is set:
   - Calls `notifyMediaTypeClear()` to broadcast media removal
   - For `/dev/cd0`: calls `DiscCamUtil::mediaOutWoPa("cd0")` if the disc was mounted and not in resume state
6. Unregisters disc if it was a PS4/PS5 type

### `AM_DiscHandler_RequestChangeLayer` — `0x003BDD00`

```c
int32_t requestChangeLayer(const char *deviceFilePath)
```

Switches to the next layer on a multi-layer hybrid disc (e.g., DVD/BD combo):

1. Looks up device info and reads the current HybridInfo (number of layers, current layer)
2. Unlocks the device (the remount needs to acquire it fresh)
3. Calls `DiscCamUtil` to prepare the layer change
4. Unmounts the current layer via `requestUnmount("/dev/cd0")`
5. Selects the next layer: `(currentLayer + 1) % numLayers`
6. Triggers remount with the new layer

## Event Notifications

The DiscHandler broadcasts events to other system components via event IDs. Each notification function maps a media type to an event ID and calls the event dispatch system.

### `AM_DiscHandler_NotifyMediaTypeDetect` — `0x003B8C10`

Maps media type → event ID (`0x2100XX`) and broadcasts. Used when a disc is first detected.

### `AM_DiscHandler_NotifyMediaTypeClear` — `0x003B8DA0`

Maps media type → event ID (`0x2200XX`) and broadcasts. Used when a disc is ejected/removed.

### `AM_DiscHandler_NotifyMount` — `0x003B8F20`

Broadcasts a mount event with the filesystem type, mount point, media type, and device path. Event IDs: `0x310001` (cd9660), `0x310002` (udf2), `0x310005` (failed/no mount).

### `AM_DiscHandler_NotifyUnmount` — `0x003B9160`

Broadcasts an unmount event. Event IDs: `0x320001` (cd9660), `0x320002` (udf2).

### `AM_DiscHandler_NotifyEjection` — `0x003B93A0`

Broadcasts disc ejection. Tracks ejection state via `g_disc_ejectionTrackingFlag` to suppress duplicate events. Event ID `0x340001` for insert/eject, `0x340002` for processing complete.

## State Queries

### `AM_DiscHandler_IsDiscMounted` — `0x003C1790`

```c
bool isDiscMounted(void)
```

Looks up `/dev/cd0` device info and returns `true` if `mountState == 1`. Thread-safe (acquires device lock).

### `AM_DiscHandler_IsBdDriveAvailable` — `0x003C1880`

```c
bool isBdDriveAvailable(void)
```

Multi-step hardware check:

1. `sceKernelHwGetBdDriveInfo(&info)` — reads drive hardware flags. Bit 0 must be set (drive present), bit 1 indicates DDD type
2. `sceKernelIccIsExtBDDriveAttached(&attached)` — checks if the external (detachable) BD drive is physically attached
3. Checks `g_ddd_pairingCompleted` — a flag that can override availability (set to `0x01` to report unavailable)

Returns true only if all checks pass.

## Auth Token Management

These functions cancel in-flight PSN authentication requests used during DDD pairing.

### `AM_DiscHandler_AuthTokenUtilCancelAccessToken` — `0x003AF2F0`

Cancels a pending NP Manager access token request via `sceNpManagerVshAbortRequest()`. Guards the global request ID at `g_disc_npAccessTokenRequestId`; skips if no request is in flight.

### `AM_DiscHandler_AuthTokenUtilCancelConsoleToken` — `0x003AF430`

Cancels a pending PFAuth console token request via `scePfAuthClientConsoleTokenAbortRequest()`. Guards the global request ID at `g_disc_pfAuthConsoleTokenRequestId`.

## Public Disc API Wrappers

These are the high-level entry points used by other SceShellCore components and IPC handlers. They delegate to the internal DiscHandler methods.

### `AM_RequestDiscMount2` — `0x003D9650`

```c
int32_t requestDiscMount2(const char *deviceFilePath)
```

High-level mount request used by IPC callers. If mounting `/dev/cd0`, first checks if `/dev/cd1` (BD emulation) is mounted and unmounts it. Then checks if `/dev/cd0` already has a detected media type (non-zero) and calls `DiscHandler::requestMountWithDiscLoading()` which triggers the full disc-loading + mount sequence.

### `AM_RequestDiscUnmount` — `0x003D9B50`

```c
int32_t requestDiscUnmount(const char *deviceFilePath, bool requestEjection)
```

Thin wrapper around `AutoMount::requestUnmount()`. Passes through the device path and ejection flag to the internal unmount handler.

### `AM_RequestDiscUnmount2` — `0x003DA000`

```c
int32_t requestDiscUnmount2(bool requestEjection)
```

Smart unmount that finds the correct device automatically. Checks `/dev/cd0` first — if mounted (`mountState == 1`), unmounts it with the given ejection flag. If `/dev/cd0` is not mounted, checks `/dev/cd1` (BD emulation) and unmounts that instead (always with ejection). Errors if neither device is mounted.

## Blu-ray Video Promotion (PromoterBdvd)

The PromoterBdvd subsystem handles Blu-ray video disc detection and promotion — determining whether a mounted BD-ROM contains valid video content and registering it with the media playback system.

### `AM_PromoterBdvd_PromoterBdvdCallbackMount` — `0x004006E0`

```c
void promoterBdvdCallbackMount(void **eventData)
```

Mount event callback registered for event `0x310002` (udf2 mount). When a UDF disc is mounted:

1. Guards against re-entry via `g_promoterBdvd_initState` state flag (0=idle, 1=processing, 2=done)
2. Reads the media type and additional features from the event data
3. Calls the BD-ROM video promotion library to analyze the disc content
4. Checks if the disc contains valid BD video format (`additionalFeatures` bit 1 = has index)
5. Broadcasts event `0x350001` with the promotion result
6. Sets state to `2` (done) and signals the condition variable

### `AM_PromoterBdvd_CheckValidVideo` — `0x00400D70`

```c
int32_t checkValidVideo(bool *isValid)
```

Iterates over all formats on the disc (via `getNumOfFormats` / `getStorageMediaData`). For each format, checks the media type against a bitmask `0x100018114` which selects BD-ROM video types (bits 2, 4, 8, 15, 16, 32). Sets `*isValid = true` if any format matches a playable video type.

### `AM_PromoterBdvd_CheckInitializeStatus` — `0x00400F00`

```c
int32_t checkInitializeStatus(void)
```

Blocks until the PromoterBdvd subsystem has finished initialization (state `g_promoterBdvd_initState == 2`). Uses a condition variable with 1-second timeout polling. Called by all video query functions before accessing promotion data.

### `AM_PromoterBdvd_UnregisterCallbacks` — `0x00400BE0`

Unregisters the mount (`0x310002`) and unmount (`0x320002`) event callbacks.

### `AM_PromoterBdvd_Terminate` — `0x00400D10`

Calls `UnregisterCallbacks()` then destroys the condition variable via `AM_CondVarUtil_Term()`.

### `AM_CheckValidVideo` — `0x00401140`

```c
int32_t checkValidVideo(bool *isValid)
```

Public wrapper. Calls `CheckInitializeStatus()` to ensure promotion is complete, then delegates to `PromoterBdvd_CheckValidVideo()`.

## Video Disc Queries

These functions query Blu-ray video disc metadata after PromoterBdvd initialization. All call `CheckInitializeStatus()` first to block until disc analysis is complete, then delegate to the BD-ROM promotion library.

### `AM_GetNumOfFormats` — `0x004011A0`

```c
int32_t getNumOfFormats(size_t *numFormats)
```

Returns the number of video formats found on the disc.

### `AM_GetStorageMediaData` — `0x00401200`

```c
int32_t getStorageMediaData(size_t index, ST_STORAGE_MEDIA_DATA *data)
```

Gets storage media metadata for a specific format index. The `ST_STORAGE_MEDIA_DATA` structure contains the media type at offset `+0x04`.

### `AM_GetVideoListData` — `0x00401270`

```c
int32_t getVideoListData(size_t index, ST_VIDEO_LIST_DATA *data)
```

Gets the video list data for a format index (titles, chapters).

### `AM_GetNumOfVideo` — `0x004012E0`

```c
int32_t getNumOfVideo(size_t formatIndex, size_t *numVideos)
```

Returns the number of video titles in a specific format.

### `AM_GetVideoData` — `0x00401350`

```c
int32_t getVideoData(size_t formatIndex, size_t videoIndex, ST_VIDEO_DATA *data)
```

Gets detailed video metadata for a specific title within a format.

### `AM_GetDiscRegionCode` — `0x004013D0`

```c
int32_t getDiscRegionCode(uint8_t *regionCode)
```

Returns the disc's region code byte. Calls `CheckInitializeStatus()` first, then reads the region from the BD-ROM data structures.

## BD Emulation

BD emulation allows mounting disc images from storage, used primarily on development kits (TESTKITs/DEXKITs). The emulated disc appears as `/dev/cd1`.

### `AM_MountBdEmu2` — `0x003DB0A0`

```c
int32_t mountBdEmu2(const char *imagePath)
```

Mounts a disc image file as an emulated BD drive:

1. Checks if `/dev/cd0` (real drive) is mounted — if so, unmounts it first
2. Clears the BD emu completion flag (`g_bdemu_completionFlag`)
3. Registers a temporary mount callback for event `0x310000`
4. Calls the internal `mountBdEmu()` to set up the emulated device
5. **Polls up to 16 seconds** (16 × `sleep(1)`) waiting for the mount callback to fire
6. After mount, checks the result flag `g_bdemu_resultFlag` — if not `1` (success), unmounts `/dev/cd1` and returns error `0x80F40020`
7. Unregisters the temporary callback

The 16-second polling loop with nested `sleep(1)` calls is a notable pattern — the developer unrolled the loop rather than using a counter.

### `AM_GetBdEmuInfo` — `0x003DB730`

```c
int32_t getBdEmuInfo(BdEmuInfo *info)
```

Thin wrapper that delegates to `_AutoMounter::BdEmuHandler::getBdEmuInfo()`. Returns information about the current BD emulation state.

## Disc Authentication (AACS/CSS Key Exchange)

The AutoMounter implements SCSI/MMC REPORT KEY and SEND KEY commands for Blu-ray and DVD disc authentication. These are used in the AACS (Advanced Access Content System) and CSS (Content Scramble System) key exchange protocols.

### `AM_Report_key_RPC` — `0x00402F10`

```c
int AutoMount::report_key_RPC(char *device, uint8_t *buffer, int *result)
```

Issues a SCSI REPORT KEY command (`0xA4`) to the BD drive via the CAM (Common Access Method) layer. Allocates an 0x800-byte data buffer, constructs a CCB (CAM Control Block) with:
- Opcode: `0xA4` (REPORT KEY)
- Allocation length: `0xC00`
- Key class: `0x08`
- Timeout: 30,000 ms
- CAM flags: `0x10440` (data-in, no auto-sense)

On success, prints "Report KEY OK" and hex-dumps the response. On SCSI error (`status & 0xBF == 0x8C`, sense key `0x02`), parses the sense data for error details.

### `AM_Send_key_RPC` — `0x00403450`

```c
int AutoMount::send_key_RPC(char *device, uint8_t keyClass)
```

Issues a SCSI SEND KEY command (`0xA3`) to the BD drive. Constructs a 6-byte key data buffer with the specified `keyClass` byte, then sends via CCB with:
- Opcode: `0xA3` (SEND KEY)
- Parameter list length: `0x800`
- Key class: `0x06`
- Timeout: 30,000 ms
- CAM flags: `0x10480` (data-out, no auto-sense)

Returns 0 on success. These two functions together implement the host-drive key exchange needed for playing protected Blu-ray and DVD content.

### `AM_DiscDeviceInfoInternal_Lock` — `0x003B7C60`

```c
int32_t _AutoMounter::DiscDeviceInfoInternal::lock()
```

Acquires the per-device mutex at offset `+0xC0` within the `DiscDeviceInfoInternal` structure. Used to serialize access to disc device state during mount/unmount/detect operations.

### `AM_DiscDeviceInfoInternal_Unlock` — `0x003B7CC0`

```c
int32_t _AutoMounter::DiscDeviceInfoInternal::unlock()
```

Releases the per-device mutex. Called after mount/unmount operations complete to allow other threads to access the device state.

## API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_DiscHandler_Init` | `0x003BC8C0` | Initialize disc device list and mutexes |
| `AM_DiscHandler_RequestMount` | `0x003BCC90` | Main mount entry point; enforces DDD gate |
| `AM_DiscHandler_RequestUnmount` | `0x003BD6A0` | Unmount and optionally eject disc |
| `AM_DiscHandler_RequestChangeLayer` | `0x003BDD00` | Switch hybrid disc layer |
| `AM_DiscHandler_MediaTypeDetectCd0` | `0x003BC500` | Detect media type on primary BD drive |
| `AM_DiscHandler_FsMountCdrom` | `0x003BBF80` | Mount cd9660 or udf2 at /mnt/disc |
| `AM_DiscHandler_MountCd9660` | `0x003B88C0` | Low-level cd9660 nmount |
| `AM_DiscHandler_MountUdf2` | `0x003B8A40` | Low-level udf2 nmount |
| `AM_DiscHandler_FsUnmountCdrom` | `0x003BC460` | Unmount disc filesystem |
| `AM_DiscHandler_NotifyMediaTypeDetect` | `0x003B8C10` | Broadcast media detection event |
| `AM_DiscHandler_NotifyMediaTypeClear` | `0x003B8DA0` | Broadcast media removal event |
| `AM_DiscHandler_NotifyMount` | `0x003B8F20` | Broadcast mount event |
| `AM_DiscHandler_NotifyUnmount` | `0x003B9160` | Broadcast unmount event |
| `AM_DiscHandler_NotifyEjection` | `0x003B93A0` | Broadcast ejection event |
| `AM_DiscHandler_IsDiscMounted` | `0x003C1790` | Check if disc is currently mounted |
| `AM_DiscHandler_IsBdDriveAvailable` | `0x003C1880` | Check if BD drive is present and attached |
| `AM_DiscHandler_AuthTokenUtilCancelAccessToken` | `0x003AF2F0` | Cancel pending NP access token request |
| `AM_DiscHandler_AuthTokenUtilCancelConsoleToken` | `0x003AF430` | Cancel pending PFAuth console token request |
| `AM_RequestEject` | `0x003C56D0` | Request disc ejection |
| `AM_GetDeviceStatus` | `0x003D9C40` | Get device mount/block status |
| `AM_GetDiscDeviceInfo` | `0x003D99E0` | Get disc device info struct |
| `AM_GetDiscRegionCode` | `0x004013D0` | Get disc region code |
| `AM_HandleDiscSuspend` | `0x003C1ED0` | Handle disc on system suspend |
| `AM_PowerOnBdDrive` | `0x003C3290` | Power on the BD drive |
| `AM_PowerOffBdDriveAndUnmountUsb` | `0x003C2900` | Power off BD drive and unmount USB |
| `AM_RequestDiscMount2` | `0x003D9650` | High-level mount request (unmounts BD emu first) |
| `AM_RequestDiscUnmount` | `0x003D9B50` | Thin unmount wrapper |
| `AM_RequestDiscUnmount2` | `0x003DA000` | Smart unmount (finds correct device automatically) |
| `AM_PromoterBdvd_PromoterBdvdCallbackMount` | `0x004006E0` | Mount callback for BD video promotion |
| `AM_PromoterBdvd_UnregisterCallbacks` | `0x00400BE0` | Unregister promotion event callbacks |
| `AM_PromoterBdvd_Terminate` | `0x00400D10` | Tear down PromoterBdvd subsystem |
| `AM_PromoterBdvd_CheckValidVideo` | `0x00400D70` | Check if disc contains valid BD video |
| `AM_PromoterBdvd_CheckInitializeStatus` | `0x00400F00` | Block until promotion analysis complete |
| `AM_CheckValidVideo` | `0x00401140` | Public wrapper for CheckValidVideo |
| `AM_GetNumOfFormats` | `0x004011A0` | Get number of video formats on disc |
| `AM_GetStorageMediaData` | `0x00401200` | Get storage media metadata by format index |
| `AM_GetVideoListData` | `0x00401270` | Get video list data by format index |
| `AM_GetNumOfVideo` | `0x004012E0` | Get number of video titles in a format |
| `AM_GetVideoData` | `0x00401350` | Get video metadata by format and title index |
| `AM_MountBdEmu2` | `0x003DB0A0` | Mount disc image as emulated BD drive |
| `AM_GetBdEmuInfo` | `0x003DB730` | Get BD emulation state info |
| `AM_Report_key_RPC` | `0x00402F10` | SCSI REPORT KEY command for AACS/CSS key exchange |
| `AM_Send_key_RPC` | `0x00403450` | SCSI SEND KEY command for AACS/CSS key exchange |
| `AM_DiscDeviceInfoInternal_Lock` | `0x003B7C60` | Acquire per-device mutex |
| `AM_DiscDeviceInfoInternal_Unlock` | `0x003B7CC0` | Release per-device mutex |

## Kernel APIs Used

| API | Purpose |
|-----|---------|
| `sceKernelMkdir` | Creates `/mnt/disc` mount point directory |
| `nmount` | Mounts cd9660 and udf2 filesystems |
| `unmount` | Unmounts disc filesystems |
| `sceKernelHwGetBdDriveInfo` | Queries BD drive hardware info (DDD support detection) |
| `sceKernelIccGetBDPowerState` | Checks BD drive power state |
| `sceKernelIccGetBDDriveChuckingState` | Checks if disc is physically seated |
| `sceNpManagerVshAbortRequest` | Cancels NP Manager access token requests |
| `scePfAuthClientConsoleTokenAbortRequest` | Cancels PFAuth console token requests |
| `ioctl` (SCSI REPORT KEY / SEND KEY) | AACS/CSS disc authentication key exchange |

## Key Globals

| Address | Name | Type | Description |
|---------|------|------|-------------|
| `0x020A4494` | `g_ddd_discMountAllowed` | `uint8_t` | Mount block flag. Must be non-zero for `requestMount` to proceed. Set to `0` by the DDD BootManager when pairing is required; cleared by the bypass payload. |
| `0x020A4470` | `g_ddd_discRegistered` | `uint32_t` | Set to `0` before `registerDisc()` for PS4/PS5 disc types. Used to track disc registration state. |
| `0x020A4474` | `g_disc_ejectionTrackingFlag` | `uint8_t` | Ejection tracking flag. Set to `1` on insert/eject, cleared on processing complete. Suppresses duplicate ejection notifications. |
| `0x020A4475` | `g_ddd_pairingCompleted` | `uint8_t` | Set to 1 after real (non-emu) pairing completes in `DddPairingSync`, cleared on cancel. When `0x01`, forces `IsBdDriveAvailable()` to return false. Not in the mount path — `RequestMount` uses `DddCheckAvailable()` instead. |
| `0x020A42F8` | `g_disc_npAccessTokenRequestId` | `int32_t` | NP Manager access token request ID. Non-zero when a request is in flight. |
| `0x020A4300` | `g_disc_pfAuthConsoleTokenRequestId` | `int32_t` | PFAuth console token request ID. Non-zero when a request is in flight. |
| `0x0206D608` | `g_ddd_isSupportedCache` | `int32_t` | Cached result of `dddIsSupported()`. Negative = not cached, 0 = no DDD, 1 = DDD present. |
