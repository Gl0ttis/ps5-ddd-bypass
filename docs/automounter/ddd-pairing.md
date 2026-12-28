# DDD Pairing Subsystem

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20

## Overview

The PS5's Blu-ray disc drive is a **Detachable Disc Drive (DDD)** — a removable component that must be cryptographically paired to its host console before the system will mount any disc media. This pairing is performed via PlayStation Network (PSN), making it impossible on jailbroken consoles that cannot reach Sony's servers.

When the console boots with an unpaired drive:

1. The AutoMounter detects the DDD hardware via `sceKernelHwGetBdDriveInfo`
2. It enters a **disc mount block** state — all `requestMount` calls are rejected
3. A pairing dialog is displayed to the user
4. If pairing fails or is cancelled, `shutdownDdd()` powers off the drive entirely

The `ps5-ddd-bypass` payload intervenes by writing `.bss` flags in SceShellCore that:
- Prevent the drive from shutting down
- Make the pairing emulation report success
- Clear the disc mount block so discs mount immediately

## DDD Detection & Availability

### AM_DiscHandler_DddIsSupported (`0x003BB340`)

Determines whether the console has DDD hardware. Calls `sceKernelHwGetBdDriveInfo(&info)` and checks bit 1 of the info byte. The result is cached in `g_ddd_isSupportedCache` so the kernel call only happens once.

```
Returns: true if DDD hardware is present (bit 1 of bdDriveInfo is clear)
Caches:  g_ddd_isSupportedCache (0x206D608)
```

If `g_ddd_isSupportedCache >= 0` (already queried), returns the cached result immediately. This is the first check in `requestMount` — non-DDD consoles skip the entire DDD code path.

### AM_DiscHandler_DddCheckAvailable (`0x003BE350`)

Verifies the DDD drive is physically present and powered on. Performs three checks in sequence:

1. `sceKernelIccIsExtBDDriveAttached(&isAttached)` — is the drive connected?
2. `sceKernelIccGetBDPowerState(&powerState)` — is the drive powered?
3. `sceKernelStat("/dev/cd0", &stat)` — does the device node exist?

Returns `0` on success, `0x80f40005` if the ICC subsystem reports the drive is unsupported.

## Disc Mount Flow

### AM_DiscHandler_RequestMount (`0x003BCC90`)

The central disc mount function. Called when a disc is inserted or on boot with a disc already present.

**Mount block gate** (the key check `ps5-ddd-bypass` targets):

```c
if (AM_DiscHandler_DddIsSupported()) {
    if (AM_DiscHandler_DddCheckAvailable() != 0) {
        // Drive not available — log and return
    }
    if (g_ddd_discMountAllowed == 0) {
        // "[DDD] Disc mount blocked!"
        return 0x80f40058;
    }
}
```

See [Disc Handler](disc-handler.md) for the full mount flow. If the mount block gate passes, the function proceeds to:

1. Acquire a `ScopeLock` on the disc device info
2. Detect media type via `MediaTypeDetectCd0` (for `/dev/cd0`) or `OpticalDisc::Mediadetectmain` (for `/dev/cd1`)
3. Notify the system of the detected media type
4. For PS4/PS5 game discs (mediaType `0xff70`–`0xff90`), call `registerDisc(mediaType)` for DRM authentication
5. Mount the filesystem via `FsMountCdrom`
6. Notify mount completion via `NotifyMount`

**Media type values:**
| Value | Type |
|-------|------|
| `0x40` | Blu-ray video disc |
| `0xff71` | PS3 disc |
| `0xff70` | PS4 disc |
| `0xff90` | PS5 disc |
| `0xffff` | Unknown/test disc |

### AM_DiscHandler_DddRequestMount (`0x003BF2E0`)

Called after successful pairing to trigger the actual disc mount. This is where `g_ddd_discMountAllowed` gets set:

```c
g_ddd_discMountAllowed = 1;    // Clear the mount block
AM_DiscHandler_DddCheckAvailable();
// Spawn "SceAutoMounterDddReqMountThread" which:
//   1. Calls sceKernelIccGetBDDriveChuckingState
//   2. Calls waitingForReleaseOfDiscMountBlockViaShellUiWhenResuming()
//   3. Calls requestMountWithDiscLoading("/dev/cd0")
```

The mount thread checks the drive's chucking state (whether a disc is physically present and loaded), waits for the ShellUI to release any UI-level mount block, then calls the actual mount.

## Pairing Flow

### AM_DiscHandler_DddPairing (`0x003BEDE0`)

The main pairing orchestrator. Takes a `DddExecutionFactor` parameter indicating what triggered the pairing (boot, user action, resume, etc.).

Flow:
1. Initialize telemetry logging (`DddEventPairingInitialize`)
2. Log the execution factor ("PairingScenario")
3. If execution factor is `6` or `7` (resume-related), call `DddRequestMount` first to try mounting before pairing
4. Call `DddPairingSync(execution_factor)` — the actual pairing attempt
5. Log the result ("VshErrorHexCode")
6. Send telemetry
7. Call `DddRequestMount()` to mount the disc on success

### AM_DiscHandler_DddPairingSync (`0x003BE890`)

The synchronous pairing worker. This is where the emulation check happens:

```c
AM_DiscHandler_DddPairingEmu(&isEmuEnabled);
if (isEmuEnabled) {
    return 0;  // Pairing "succeeded" via emulation
}
// Initialize DddPairingClient
// Call DddPairingClient::Pairing(execution_factor)
// Log "PairingTimeElapsed" and "IsPairingSuccess"
// Terminate DddPairingClient
// Set g_ddd_pairingCompleted = 1 (pairing completed flag)
```

If emulation is enabled (either by dipswitch or bypass flags), pairing returns success immediately without touching the network.

## Pairing Emulation

### AM_DiscHandler_DddPairingEmu (`0x003BE5A0`)

Sony's built-in test/factory mode for DDD pairing. The function checks a series of `.bss` flags and a kernel dipswitch:

```c
*isEmuEnabled = true;   // Assume emu by default

// Check flags at gate1+1 through gate1+8
if (g_ddd_pairingEmu == 0x01)      return;  // gate1+1 — bypass triggers here
if (g_ddd_pairingEmuFlag2 == 0x01) return;  // gate1+2
if (g_ddd_pairingEmuFlag3 == 0x01) return;  // gate1+3
if (g_ddd_pairingEmuFlag4 == 0x01) return;  // gate1+4
if (g_ddd_pairingEmuFlag5 == 0x01) return;  // gate1+5
if (g_ddd_pairingEmuFlag6 == 0x01) return;  // gate1+6
if (g_ddd_cancelSkip == 0x01)      return;  // gate1+7
if (g_ddd_pairingEmuFlag8 == 0x01) return;  // gate1+8

// Check kernel dipswitch
if (sceKernelCheckDipsw(0x4E) != 0) {
    return;  // SCE_KERNEL_DIPSW_ENABLE_DDD_EMU is set
}

*isEmuEnabled = false;  // No emulation available
```

**Dipswitch `0x4E`** (`SCE_KERNEL_DIPSW_ENABLE_DDD_EMU`): A factory/QA flag that enables DDD pairing emulation on retail hardware. Not normally set on consumer consoles.

**Flag severity levels:** The first flag (`g_ddd_pairingEmu`, gate1+1) is logged at **MSG** level — this is the intended factory/QA test path. Flags 2–8 are logged at **ERROR** level, indicating unexpected states. The `ps5-ddd-bypass` payload writes `0x01` to `g_ddd_pairingEmu` (gate1+1) specifically because it triggers the clean emulation path, causing this function to return immediately with `isEmuEnabled = true`.

### AM_DiscHandler_CheckDddPairingStatusEmu (`0x003BE270`)

Checks whether the pairing status check should be emulated:

```c
*isEmuEnabled = true;
if (sceKernelCheckDipsw(0x4E) == 0) {
    if (g_ddd_emuStatusOverride == 0x01) {
        return;  // Bypass flag set
    }
    *isEmuEnabled = false;
}
// Dipswitch set — emu enabled
```

### AM_DiscHandler_CheckDddPairingStatus (`0x003BB650`)

The main pairing status check called during boot. Calls `CheckDddPairingStatusEmu` first; if emulation is not enabled, calls a function that queries the actual SBL (Secure Boot Loader) pairing status via `sceSblDddGetPairingStatus`.

## DDD Pairing Client

The `DddPairingClient` is an HTTP client that communicates with Sony's PSN servers to perform the actual cryptographic pairing. It uses the PS5's networking stack (`sceNetPool`, `sceSsl`, `sceHttp`).

### AM_DiscHandler_DddPairingClient_Create (`0x003C6740`)

Initializes the network stack for pairing:
1. `sceNetPoolCreate("sceDDDpairingClient", ...)` — create network pool
2. `sceSslInit(...)` — initialize SSL
3. `sceHttpInit(netPoolId, sslId, ...)` — initialize HTTP
4. `sceHttpCreateTemplate(httpId, userAgent, 2, 1)` — create HTTP template

The user agent string is stored in the client object at offset `0x68`.

### AM_DiscHandler_DddPairingClient_Pairing (`0x003C6D10`)

Performs the actual PSN pairing request:
1. Sets the client state to `1` (pairing in progress) atomically
2. Logs "ConnectionStatus: pairing" via telemetry
3. Calls `sceSblDddGetPairingStatus(&status)` to get current pairing state
4. If status indicates already paired (values 1, 3, or 4), returns success
5. If status is `0` (not paired), proceeds with PSN HTTP request (error path in decompilation)

**Pairing status values** (from `sceSblDddGetPairingStatus`):
| Value | Meaning | Treated as paired? |
|-------|---------|-------------------|
| `0` | Not paired | No — proceeds with PSN request |
| `1` | Paired | Yes — returns success |
| `2` | Factory paired (needs consumer pairing) | No — proceeds with PSN request |
| `3` | Paired (alternate) | Yes — returns success |
| `4` | Factory paired to another console | Yes — returns success |

The "already paired" check uses bitmask `0x1A` (`0b11010`), matching values 1, 3, and 4.

### AM_DiscHandler_DddPairingClient_UnPairing (`0x003C7B40`)

Reverses a pairing. Sets client state to `2` (unpairing), logs "ConnectionStatus: unpairing", then calls `sceSblDddGetPairingStatus` and proceeds if the drive is in paired state.

### AM_DiscHandler_DddPairingClient_Cancel (`0x003C9900`)

Cancels an in-progress pairing/unpairing request:
1. Sets cancel flag at offset `0x90` atomically
2. Calls `AuthTokenUtilCancelAccessToken` and `AuthTokenUtilCancelConsoleToken`
3. If an HTTP request is active (`s_requestId > 0`), calls `sceHttpAbortRequest`

### AM_DiscHandler_DddPairingClient_CancelAllRequest (`0x003C9660`)

Cancels all pending requests and waits for the client to finish:
1. Calls `Cancel` on the singleton instance
2. If the client mutex is locked (operation in progress), optionally waits in a polling loop (1ms intervals) until the instance is released

### AM_DiscHandler_DddPairingClient_IsNeedShutdownDdd (`0x003C95B0`)

Checks whether the DDD should be shut down after a failed pairing:
```c
*isNeedShutdown = (clientInstance->state < 2);  // true if state is 0 or 1
```
State `2` (unpairing) means the drive should stay up.

### AM_DiscHandler_DddPairingClient_Destroy (`0x003C6B10`)

Tears down the network stack in reverse order:
1. `sceHttpDeleteTemplate`
2. `sceHttpTerm`
3. `sceSslTerm`
4. `sceNetPoolDestroy`

Each handle is zeroed after teardown. Protected by the client mutex.

### AM_DiscHandler_DddPairingClient_Terminate (`0x003C6960`)

Destroys the client singleton completely. Acquires the global mutex (`DAT_020a4d68`), calls `Destroy` to tear down the network stack, frees internal strings (user agent at offset `0x68`, URL at offset `0x18`), destroys the instance mutex, frees the instance memory, and zeroes the global singleton pointer (`DAT_020a4d60`).

## Pairing Cancel & Shutdown

### AM_DiscHandler_DddPairingCancel (`0x003C00D0`)

Called when the user dismisses the pairing dialog:

```c
*isNeedShutdownDdd = true;
g_ddd_pairingCompleted = 0;   // Clear pairing completed flag

if (g_ddd_cancelSkip == 0x01) {
    return;  // Bypass: skip CancelAllRequest, but isNeedShutdownDdd is still true
}

DddPairingClient_IsNeedShutdownDdd(isNeedShutdownDdd);
DddPairingClient_CancelAllRequest(execution_factor, true);
```

**Note:** `g_ddd_cancelSkip` prevents `CancelAllRequest()` from being called, but the caller still receives `isNeedShutdownDdd = true` (set at the top of the function). It is `g_ddd_shutdownSkip` that actually blocks the shutdown from executing in `ShutdownDdd()`. Both flags work together: `cancelSkip` prevents the cancel path, `shutdownSkip` prevents the drive power-off.

### AM_DiscHandler_ShutdownDdd (`0x003BBD90`)

Powers off the DDD:

```c
if (g_ddd_shutdownSkip == 0x01) {
    return;  // Bypass: don't shut down
}
sceKernelIccDisableExtBDDriveOperation();
```

The `g_ddd_shutdownSkip` flag is the most critical bypass — without it, the drive is powered off when pairing fails.

## Unpairing

### AM_DiscHandler_DddUnPairing (`0x003BFC50`)

Orchestrates drive unpairing. Checks dipswitch `0x4E` for emulation first. For execution factor `8` (requires debug menu), checks `sceKernelGetDebugMenuModeForRcmgr`. Otherwise, calls `DddUnPairingAsync`.

### AM_DiscHandler_DddUnPairingSync (`0x003BF690`)

Synchronous unpairing: initializes `DddPairingClient`, calls `UnPairing()`, logs telemetry, then terminates the client.

### AM_DiscHandler_DddUnPairingAsync (`0x003BFA80`)

Spawns "SceAutoMounterDddUnPairThread" which calls `DddUnPairingSync` and sends telemetry with scenario "UNPAIRING".

## Boot Sequence

### AM_DiscHandler_CheckDddConnectionBootSequence (`0x003BA320`)

Called during SceShellUI boot. Reads the DDD connection status register (`sceRegMgrGetInt(0xDE020300)`) and processes bitfield flags:

| Bit | Meaning | Action |
|-----|---------|--------|
| `0x01` | Proper attach detected | Clear flag, send telemetry |
| `0x02` | Improper detach detected | Clear flag, trigger shutdown dialog |
| `0x04` | Unknown event | Clear flag |
| `0x08` | Drive swap detected | Clear bit, set improper detach |
| `0x10` | Another swap variant | Clear bit, set improper detach |

Each bit is processed independently and the register is written back after each change.

### AM_DiscHandler_SendTelemetryDddProperAttachDetach (`0x003B9E80`)

Monitors DDD physical connection state changes. Checks `sceKernelIccIsExtBDDriveAttached` and sends "Attach"/"Detach" telemetry events when the state changes. Tracks the state using bit 5 (`0x20`) of the connection status register.

## Bypass Mechanism

The `ps5-ddd-bypass` payload writes six `.bss` flags to make the DDD subsystem behave as if pairing succeeded:

| Flag | Address (13.20) | Purpose |
|------|----------------|---------|
| `g_ddd_shutdownSkip` | `0x20F411F` | Prevents `shutdownDdd()` from powering off the drive |
| `g_ddd_pairingEmu` | `0x20F4120` | Makes `dddPairingEmu()` return "emulation enabled" |
| `g_ddd_cancelSkip` | `0x20F4126` | Prevents the pairing cancel handler from running |
| `g_ddd_emuStatusOverride` | `0x20F412B` | Makes `checkDddPairingStatusEmu()` return "emu enabled" |
| `g_ddd_discMountAllowed` | `0x20A4494` | Clears the disc mount block in `requestMount()` |
| `g_ddd_pairingCompleted` | `0x20A4475` | Marks pairing as completed (survives rest mode resume) |

The first four flags are contiguous (offsets from a base address at `gate1 = 0x20F411F`). The mount block and pairing completed flags are in a separate `.bss` region.

**How the bypass works:**

1. `g_ddd_shutdownSkip = 1` → `shutdownDdd()` returns immediately, drive stays powered
2. `g_ddd_pairingEmu = 1` → `dddPairingEmu()` reports emu enabled, `dddPairingSync()` returns success without touching the network
3. `g_ddd_cancelSkip = 1` → If the pairing dialog is cancelled, the cancel handler is skipped
4. `g_ddd_emuStatusOverride = 1` → `checkDddPairingStatusEmu()` reports emu enabled
5. `g_ddd_discMountAllowed = 1` → `requestMount()` skips the "Disc mount blocked" check, allowing immediate disc mounting
6. `g_ddd_pairingCompleted = 1` → Marks pairing as done so resume-from-rest-mode checks pass

Flag 5 is the most important for user experience: without it, discs don't mount until the pairing dialog is manually dismissed, even with all other flags set.

Flag 6 fixes rest mode: `DddPairingSync()` returns early via the emu path *before* setting `g_ddd_pairingCompleted = 1` (that happens only after `DddPairingClient_Terminate()`). On resume, the system calls `DddShutDownForSystemResumeNative` which re-checks pairing status — without flag 6, it sees pairing incomplete and shows "Can't use your disc drive."

**Critical timing constraint:** The payload must run while the pairing dialog is still on screen. If the user dismisses the dialog before running the payload, `DddPairingCancel` calls `ShutdownDdd()`, which powers off the drive via `sceKernelIccDisableExtBDDriveOperation()`. Although a power-on API exists (`AM_PowerOnBdDrive`), the drive ignores it once it has entered the ICC shutdown state. The bypass flags can only prevent a *future* shutdown, not reverse one that already happened. A reboot is required to recover.

## API Reference

| Function | Address | Description |
|----------|---------|-------------|
| `AM_DiscHandler_DddIsSupported` | `0x003BB340` | Check if DDD hardware is present |
| `AM_DiscHandler_DddCheckAvailable` | `0x003BE350` | Check drive attached, powered, device node exists |
| `AM_DiscHandler_CheckDddPairingStatus` | `0x003BB650` | Check pairing status (with emu check) |
| `AM_DiscHandler_CheckDddPairingStatusEmu` | `0x003BE270` | Check if pairing status should be emulated |
| `AM_DiscHandler_DddPairingEmu` | `0x003BE5A0` | Pairing emulation check (dipswitch + flags) |
| `AM_DiscHandler_DddPairing` | `0x003BEDE0` | Main pairing orchestrator |
| `AM_DiscHandler_DddPairingSync` | `0x003BE890` | Synchronous pairing (emu check → PSN client) |
| `AM_DiscHandler_DddPairingCancel` | `0x003C00D0` | Cancel pairing, determine if shutdown needed |
| `AM_DiscHandler_DddUnPairing` | `0x003BFC50` | Main unpairing orchestrator |
| `AM_DiscHandler_DddUnPairingSync` | `0x003BF690` | Synchronous unpairing |
| `AM_DiscHandler_DddUnPairingAsync` | `0x003BFA80` | Async unpairing thread |
| `AM_DiscHandler_DddRequestMount` | `0x003BF2E0` | Set mount_allowed, spawn mount thread |
| `AM_DiscHandler_DddGetDeviceInfo` | `0x003C01E0` | Get DDD device info (attached, powered) |
| `AM_DiscHandler_DddRequestInfoDump` | `0x003C03D0` | Debug info dump (requires debug menu) |
| `AM_DiscHandler_ShutdownDdd` | `0x003BBD90` | Power off BD drive |
| `AM_DiscHandler_RequestMount` | `0x003BCC90` | Main disc mount (mount block gate + FS mount) |
| `AM_DiscHandler_CheckDddConnectionBootSequence` | `0x003BA320` | Boot-time DDD connection status |
| `AM_DiscHandler_SendTelemetryDddProperAttachDetach` | `0x003B9E80` | Telemetry for attach/detach events |
| `AM_DiscHandler_DddPairingClient_Create` | `0x003C6740` | Initialize PSN networking stack |
| `AM_DiscHandler_DddPairingClient_Destroy` | `0x003C6B10` | Destroy client singleton |
| `AM_DiscHandler_DddPairingClient_Terminate` | `0x003C6960` | Tear down network stack |
| `AM_DiscHandler_DddPairingClient_Pairing` | `0x003C6D10` | PSN pairing request |
| `AM_DiscHandler_DddPairingClient_UnPairing` | `0x003C7B40` | PSN unpairing request |
| `AM_DiscHandler_DddPairingClient_Cancel` | `0x003C9900` | Cancel active HTTP requests |
| `AM_DiscHandler_DddPairingClient_CancelAllRequest` | `0x003C9660` | Cancel all and wait |
| `AM_DiscHandler_DddPairingClient_IsNeedShutdownDdd` | `0x003C95B0` | Check if drive should be shut down |
| `AM_DiscHandler_DddUnPairingAsync_2` | `0x003C4450` | Thread-entry lambda wrapper for async unpairing |
| `AM_DiscHandler_DddRequestMount_2` | `0x003C45C0` | Thread-entry lambda wrapper for mount request |

## Key Globals

| Address | Name | Type | Description |
|---------|------|------|-------------|
| `0x20F411F` | `g_ddd_shutdownSkip` | `uint8_t` | 1 = skip `shutdownDdd()` |
| `0x20F4120` | `g_ddd_pairingEmu` | `uint8_t` | 1 = pairing emulation enabled |
| `0x20F4121` | `g_ddd_pairingEmuFlag2` | `uint8_t` | Secondary emu flag |
| `0x20F4122` | `g_ddd_pairingEmuFlag3` | `uint8_t` | Secondary emu flag |
| `0x20F4123` | `g_ddd_pairingEmuFlag4` | `uint8_t` | Secondary emu flag |
| `0x20F4124` | `g_ddd_pairingEmuFlag5` | `uint8_t` | Secondary emu flag |
| `0x20F4125` | `g_ddd_pairingEmuFlag6` | `uint8_t` | Secondary emu flag |
| `0x20F4126` | `g_ddd_cancelSkip` | `uint8_t` | 1 = skip pairing cancel handler |
| `0x20F4127` | `g_ddd_pairingEmuFlag8` | `uint8_t` | Secondary emu flag |
| `0x20F412B` | `g_ddd_emuStatusOverride` | `uint8_t` | 1 = override checkDddPairingStatusEmu |
| `0x20A4494` | `g_ddd_discMountAllowed` | `uint8_t` | 1 = disc mounting allowed (mount block cleared) |
| `0x20A4475` | `g_ddd_pairingCompleted` | `uint8_t` | Set to 1 after real (non-emu) pairing completes, cleared on cancel. Also read by `IsBdDriveAvailable()`: when `0x01`, forces that function to return false. The emu path in `DddPairingSync` returns before setting this, so it stays 0 during emulated pairing. |
| `0x20A4470` | `g_ddd_discRegistered` | `uint32_t` | Cleared when registerDisc is called |
| `0x206D608` | `g_ddd_isSupportedCache` | `int32_t` | Cached DddIsSupported result (-1 = not queried) |

## Kernel APIs Used

| API | Purpose |
|-----|---------|
| `sceKernelHwGetBdDriveInfo` | Query BD drive hardware info |
| `sceKernelIccIsExtBDDriveAttached` | Check if external BD drive is connected |
| `sceKernelIccGetBDPowerState` | Check BD drive power state |
| `sceKernelIccDisableExtBDDriveOperation` | Power off the BD drive |
| `sceKernelIccGetBDDriveChuckingState` | Check if disc is physically loaded |
| `sceKernelCheckDipsw(0x4E)` | Check DDD emulation dipswitch |
| `sceKernelGetDebugMenuModeForRcmgr` | Check debug menu mode |
| `sceSblDddGetPairingStatus` | Get SBL-level pairing status |
| `sceRegMgrGetInt/SetInt(0xDE020300)` | Read/write DDD connection status register |
