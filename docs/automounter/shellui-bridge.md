# SceShellUI AutoMounter Bridge

> Part of the [AutoMounter Documentation](README.md) | Firmware: 13.20

## Overview

The DDD pairing dialog and disc mount notifications are managed by SceShellUI through a chain of Mono AOT and native modules that bridge into SceShellCore's AutoMounter via IPMI.

```
SceShellUI process
│
├── Sce.Vsh.ShellUI.Legacy.dll.elf          (Mono AOT — BootManager, dialog lifecycle)
│       │
│       ▼
├── Sce.Vsh.AutoMounterWrapper.dll.elf      (Mono AOT — DllImport native bridge)
│       │
│       ▼
├── libSceAutoMounterClient.sprx            (native — IPMI client)
│       │
│       ▼  (async IPMI: begin → wait → end)
│
SceShellCore process
│
└── AutoMounter IPC handlers (sceAutoMounterIpc::*)
```

## BootManager DDD Flow

The BootManager in `Sce.Vsh.ShellUI.Legacy.dll.elf` runs a boot sequence of async state machines. The DDD-related steps are:

| Order | State Machine | MethodDef | Description |
|-------|--------------|-----------|-------------|
| 33 | `EvalAutoMounterFirst` | `d__33` | Boot-time AutoMounter initialization |
| 34 | `EvalAutoMounterSecond` | `d__34` | Secondary AutoMounter initialization |
| 35 | `EvalDDDCheckImproperAttachDetach` | `d__35` | Check for improper drive detach events |
| 36 | `EvalDDDPairingClient` | `d__36` | **DDD pairing dialog** — shows dialog, waits for user, triggers pairing |
| 54 | `EvalDDDFwUpdate` | `d__54` | BD drive firmware update check |

### EvalDDDPairingClient (`d__36`)

The async state machine that manages the DDD pairing dialog:

1. Calls `sceAutoMounterCheckDddPairingStatus` (IPMI to SceShellCore)
2. If pairing is needed, opens the "Disc Drive" dialog
3. Waits for user to press OK
4. Calls `sceAutoMounterDddPairing` (IPMI to SceShellCore)
5. Receives pairing result
6. On success: closes dialog, proceeds to mount
7. On failure: shows error, optionally retries

The dialog ("Your disc drive is connected to your PS5. To use your disc drive, register it to your PS5.") is a React Native component, not a `sceSystemModalDialog`. It cannot be closed via `sceSystemModalDialogClose()`.

Associated lambdas:
- `b__36_0` — first callback (dialog setup)
- `b__1` — callback
- `b__36_2` — callback
- `b__36_3` — callback
- `b__4` — callback
- `b__5` — callback

## AutoMounterWrapper Module

`Sce.Vsh.AutoMounterWrapper.dll.elf` is a Mono AOT compiled C# module loaded into SceShellUI. It provides DllImport native wrappers that bridge C# calls to `libSceAutoMounterClient.sprx`.

### Module Identification

At runtime, the module is loaded as one of SceShellUI's dynamic libraries (handle varies per boot). It can be identified by scanning for the string `"sceAutoMounterDddPairingNative"` at offset `0x20B55` from the module's mapbase.

### Trampoline Table

The Mono AOT method table is at offset `0x18C90` with 268 entries. Indices 0–69 contain real methods; 70+ are stubs.

Each DllImport wrapper method follows the same pattern:
1. Check a lazy-init flag in the `.bss` section
2. If not initialized, call `FUN_00000230(method_index)` to resolve the native P/Invoke target
3. Call the resolved native function (NID-encoded import from `libSceAutoMounterClient.sprx`)
4. On error, throw via Mono exception handling

### Method Table

#### DllImport Native Wrappers

| Index | Offset | Name | Description |
|-------|--------|------|-------------|
| 36 | `0x0C90` | `InitializeExternalHddMountNative` | External HDD mount init |
| 37 | `0x0D20` | `CheckDddConnectionStatusBootSeqNative` | DDD connection status at boot |
| 38 | `0x0DB0` | `M2RemoveEncryptionKeyFileNative` | M.2 encryption key removal |
| 39 | `0x0E40` | `DddShutDownForSystemResumeNative` | DDD shutdown on resume |
| **40** | **`0x0ED0`** | **`DddPairingNative`** | **DDD pairing IPMI bridge (1 param: executionFactor)** |
| 41 | `0x0F60` | `DddUnPairingNative` | DDD unpairing |
| 42 | `0x0FF0` | `M2FsckNative` | M.2 filesystem check |
| 43 | `0x1080` | `M2GetProgressOfFsckNative` | M.2 fsck progress |
| 44 | `0x1110` | `DddPairingCancelNative` | Cancel in-progress pairing |
| 45 | `0x11A0` | `M2ReadFormatVersionNative` | M.2 format version read |
| 46 | `0x1230` | `M2WriteFormatVersionNative` | M.2 format version write |
| 47 | `0x12D0` | `NotificationOfOobeCompletionNative` | OOBE completion notification |
| 48 | `0x1360` | `NotificationOfHealthWarningDialogCompletionNative` | Health warning completion |
| 49 | `0x13F0` | `M2GetDeviceInfoNative` | M.2 device info (larger wrapper, 208 bytes) |
| 50 | `0x14C0` | `DddGetDeviceInfoNative` | DDD device info |
| 51 | `0x1550` | `DddRequestInfoDumpNative` | DDD debug info dump |
| 52 | `0x15E0` | `M2ExistsNative` | M.2 existence check |
| 53 | `0x1670` | `CheckDddPairingStatusNative` | DDD pairing status query |
| 54 | `0x1700` | `GetProgressOfM2FormatNative` | M.2 format progress |
| 60 | `0x17E0` | `M2FormatNative` | M.2 format |
| 68 | `0x1C40` | `DddRequestMountNative` | DDD mount request |

#### Class Methods (indices 0–5)

| Index | Offset | Size | Description |
|-------|--------|------|-------------|
| 0 | `0x0730` | 16 | Constructor/property |
| 1 | `0x0740` | 16 | Constructor/property |
| 2 | `0x0750` | 112 | Class method |
| 3 | `0x07C0` | 112 | Class method |
| 4 | `0x0830` | 16 | Constructor/property |
| 5 | `0x0840` | 192 | Class method |

Indices 6–35 are 16-byte property getters/setters. Indices 55–59 are small non-DllImport methods.

### Key Method: DddPairingNative (Index 40)

```
Offset:    0x0ED0 (from module mapbase)
Signature: static int DddPairingNative(int executionFactor)
Params:    RDI = execution factor (0 = boot)
Returns:   int (0 = success)
```

This is the IPMI bridge that the BootManager calls when the user presses OK on the DDD pairing dialog. It is a static DllImport wrapper — no `this` pointer required.

Call chain:
1. `DddPairingNative(0)` — Mono AOT wrapper
2. → `sceAutoMounterDddPairing(executionFactor)` — P/Invoke into `libSceAutoMounterClient.sprx`
3. → `beginDddPairing` / `endDddPairing` — async IPMI to SceShellCore
4. → `AM_DiscHandler_DddPairing` → `DddPairingSync` → emu check → success
5. ← IPMI response returns to SceShellUI
6. ← BootManager receives success → closes dialog

With bypass flags set in SceShellCore, step 4 succeeds immediately via the pairing emulation path. The IPMI response flows back through the chain and the BootManager's `EvalDDDPairingClient` state machine advances past the dialog.

## libSceAutoMounterClient.sprx

The native IPMI client library. Uses `IPMI::Client` for asynchronous communication with SceShellCore's AutoMounter IPC handlers.

### Initialization

| Function | Description |
|----------|-------------|
| `sceAutoMounterClientInit` (`0x0270`) | Initialize IPMI client, create event flags |
| `sceAutoMounterClientTerm` (`0x0A40`) | Terminate IPMI client |
| `sceAutoMounterClientRegisterCallback` (`0x0D20`) | Register event callback |
| `sceAutoMounterClientUnregisterCallback` (`0x0DB0`) | Unregister event callback |

### DDD IPMI Functions

All DDD operations use the async begin/wait/end pattern:

| Function | Description |
|----------|-------------|
| `beginDddPairing` | Start async IPMI pairing request |
| `endDddPairing` | Collect pairing result |
| `beginDddPairingCancel` | Start async IPMI cancel request |
| `endDddPairingCancel` | Collect cancel result |
| `checkDddPairingStatus` | Synchronous IPMI status query |

The async pattern:
```
beginDddPairing(client, &ticket, &eventNotifee, executionFactor)
    → SceShellCore receives IPMI, runs DddPairing
sceKernelWaitEventFlag(eventNotifee, ...)
    → waits for SceShellCore's IPMI response
endDddPairing(client, ticket, &result)
    → collects the pairing result
```

### USB / Device Functions

| Function | Description |
|----------|-------------|
| `sceAutoMounterClientGetUsbDeviceList` (`0x0EA0`) | Get list of connected USB devices |
| `sceAutoMounterClientGetUsbDeviceInfo` (`0x0FF0`) | Get info for a specific USB device |

## Dialog Dismiss

The DDD pairing dialog is an RNPS scene (NPXS40021) managed by the `DialogManager` singleton in the `Sce.Vsh.ShellUI.SystemModalDialog.dll.sprx` Mono AOT module. It is **not** a system modal dialog — `sceSystemModalDialogClose()` has no effect on it.

### What doesn't work

- **`sceSystemModalDialogClose()`** — wrong dialog type (this is a React Native RNPS scene, not a native system modal)
- **`MenuBase.RequestToClose` (MethodDef 0x06000045, index 68)** — crashes SceShellUI because it's an instance method on `MenuBase`, called with null `this`. The old commit (33c6b40) used this index incorrectly.
- **`DialogManager.RequestToClose(openId, processId)` (MethodDef 0x0600001E, index 29, offset +0x93F50)** — requires the active dialog's `openId` which is tracked internally by the BootManager, not easily discoverable at runtime
- **Calling `DddPairingNative` via ptrace** — the IPMI round-trip succeeds in SceShellCore, but the result returns to the ptrace thread, not the BootManager's async state machine. The dialog stays open.

### What works: `DialogManager.CloseAndClearAllMenus()`

```
MethodDef:  0x0600001C (method index 27)
Offset:     +0x93E90 from SystemModalDialog module mapbase
Signature:  void CloseAndClearAllMenus()  (instance, no params besides this)
```

This method tears down all active dialog scenes managed by the `DialogManager`. It takes only the `DialogManager` singleton pointer as `this` — no `openId` or other state needed.

**Implementation:**

1. Find the SystemModalDialog module via `kernel_dynlib_handle(sui_pid, "Sce.Vsh.ShellUI.SystemModalDialog.dll.sprx", &handle)`
2. Get its mapbase via `kernel_dynlib_mapbase_addr(sui_pid, handle)`
3. ptrace-call the `DialogManager.get_Instance()` accessor at `mapbase + smd_accessor` to get the singleton pointer
4. ptrace-call `CloseAndClearAllMenus()` at `mapbase + smd_close` with `RDI = singleton pointer`

Both offsets are per-firmware — they are Mono AOT compiled code offsets from the .NET MethodDef tokens, resolved via the module's `method_addresses` table. They correspond to fixed MethodDef tokens (`0x06000017` for `get_Instance`, `0x0600001C` for `CloseAndClearAllMenus`) but shift across firmware versions as the module is recompiled. Notable variations:

| Firmware | `smd_accessor` | `smd_close` |
|----------|---------------|-------------|
| 7.00–7.20 | `0x7E430` | `0x38B0` |
| 7.40–7.61 | `0xC50` | `0x7E730` |
| 10.x, 11.00 | `0xC90` | varies |
| Most others | `0xC50` | varies |

### DialogManager Class (MethodDef tokens)

| Token | Method | Description |
|-------|--------|-------------|
| `0x06000017` | `get_Instance` | Static accessor for the singleton (per-firmware offset) |
| `0x06000018` | `.ctor` | Constructor, seeds 69 DialogConfigs + 17 MenuBase handlers |
| `0x0600001C` | `CloseAndClearAllMenus` | Closes all active dialog scenes (per-firmware offset) |
| `0x0600001D` | `RequestToOpen` | Opens a dialog by DialogParam |
| `0x0600001E` | `RequestToClose` | Closes a specific dialog by openId |
| `0x06000021` | `CheckDialogExist` | Check if a dialog name is active |
| `0x06000024` | `RequestToExecuteCustomAction` | Send a custom action result to a dialog |
