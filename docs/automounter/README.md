# PS5 AutoMounter System

Research documentation for the AutoMounter subsystem in `SceShellCore.elf`, reverse-engineered from PS5 firmware 13.20.

The AutoMounter is a system-level userland service in SceShellCore responsible for managing all removable and internal storage on the PS5: disc drives (Blu-ray, PS3/PS4/PS5 game discs), USB mass storage, external HDDs, the internal M.2 NVMe SSD expansion slot, and BD emulation for development kits.

## Architecture

The AutoMounter is organized into several subsystems:

| Subsystem | Prefix | Description |
|-----------|--------|-------------|
| [Disc Handler](disc-handler.md) | `AM_DiscHandler_` | Optical disc mount/unmount, media type detection, filesystem operations |
| [DDD Pairing](ddd-pairing.md) | `AM_DiscHandler_Ddd*` | Detachable Disc Drive pairing, emulation, and bypass |
| [M2 Handler](m2-handler.md) | `AM_M2Handler_` | Internal M.2 NVMe SSD format, encryption, filesystem check |
| [USB Handler](usb-handler.md) | `AM_UsbDeviceManager_`, `AM_GetUsb*` | USB storage discovery, mount/unmount, external HDD |
| [Infrastructure](infrastructure.md) | Various | MelUtil, EventSorter, Logger, IPC, utilities |
| [SceShellUI Bridge](shellui-bridge.md) | `AMW_*` | AutoMounterWrapper, BootManager dialog flow, IPMI bridge |
| [Error Codes](error-codes.md) | `0x80F4xxxx` | System error code reference with cross-references |

## Key Components

### Cross-Process Architecture

The AutoMounter spans multiple processes and modules:

```
SceShellUI (React Native / Mono AOT)
│
├── Sce.Vsh.ShellUI.Legacy.dll.elf
│   └── BootManager
│       ├── EvalDDDPairingClient     — async state machine for pairing dialog
│       ├── EvalAutoMounterFirst     — boot-time automounter init
│       └── EvalAutoMounterSecond    — secondary automounter init
│
├── Sce.Vsh.AutoMounterWrapper.dll.elf (Mono AOT → native bridge)
│   ├── sceAutoMounterDddPairingNative        — IPMI bridge: DDD pairing
│   ├── sceAutoMounterDddPairingCancelNative  — IPMI bridge: cancel pairing
│   ├── sceAutoMounterCheckDddPairingStatusNative — IPMI bridge: check status
│   └── sceAutoMounterDddRequestMountNative   — IPMI bridge: request mount
│
├── libSceAutoMounterClient.sprx (native IPMI client)
│   ├── beginDddPairing / endDddPairing  — async IPMI request/response
│   ├── checkDddPairingStatus            — synchronous IPMI query
│   └── Uses IPMI::Client for IPC with SceShellCore
│
SceShellCore (native C++)
│
├── AutoMounter (_AutoMounter::DiscHandler)
│   ├── DddPairing / DddPairingSync     — pairing orchestrator
│   ├── DddRequestMount                 — sets mount_allowed, spawns mount thread
│   ├── RequestMount                     — gate check + filesystem mount
│   └── ShutdownDdd                      — powers off drive via ICC
│
├── IPC handlers (sceAutoMounterIpc::*)
│   ├── checkDddConnectionStatusInShellUIBootSequence
│   └── dddRequestMount
│
└── PSM event notifier
    └── sceShellCoreUtilPostPsmEventToShellUI — sends events to React Native shell
```

The DDD pairing dialog flow crosses this boundary:
1. **SceShellUI** BootManager detects unpaired DDD → opens dialog
2. User presses OK → BootManager calls `sceAutoMounterDddPairingNative`
3. **AutoMounterWrapper** bridges to `libSceAutoMounterClient`
4. **libSceAutoMounterClient** sends async IPMI (`beginDddPairing`) to SceShellCore
5. **SceShellCore** runs `DddPairing` → emu succeeds → IPMI response
6. **libSceAutoMounterClient** receives response (`endDddPairing`)
7. **AutoMounterWrapper** returns success to BootManager
8. **BootManager** closes dialog, calls mount

The pairing IPMI call is async (begin/wait-on-event/end pattern), not a simple synchronous RPC.

### SceShellCore Process

The AutoMounter runs inside `SceShellCore` (PID varies), the main system shell process. It manages hardware through:
- **ICC** (Inter-Chip Communication) — talks to the BD drive controller
- **IPMI** (Inter-Process Message Interface) — communicates with SceShellUI for dialogs
- **MEL** (Media Event Listener) — receives mount/eject/insert events from the kernel
- **PSM** (PlayStation Manager) — sends UI events to the React Native shell

### Device Nodes

| Device | Path | Description |
|--------|------|-------------|
| Blu-ray drive | `/dev/cd0` | Primary optical disc device |
| CD-ROM (alt) | `/dev/cd1` | Alternative disc device path |
| ICC BD drive | `/dev/icc_bddrive` | ICC communication with BD drive controller |
| DDD interface | `/dev/ddd` | DDD pairing/status interface |
| Disc mount | `/mnt/disc` | Mount point for optical media |
| USB storage | `/mnt/usb0`–`/mnt/usb7` | Mount points for USB devices |

### Naming Convention

All functions use the `AM_` prefix (AutoMounter), followed by the class hierarchy:

```
AM_DiscHandler_RequestMount          — _AutoMounter::DiscHandler::requestMount
AM_DiscHandler_DddPairingClient_Create — _AutoMounter::DiscHandler::DddPairingClient::create
AM_M2Handler_M2Format                — _AutoMounter::M2Handler::m2Format
AM_MelUtil_Initialize                — sceAutomounterMelUtil::initializeForAutoMounter
AM_EventSorter_PostEvent             — sceAutoMounter::eventSorterPostEvent
AM_Ipc_CheckDddBootSequenceHandler   — sceAutoMounterIpc handler
```

### Global Variables (13.20 offsets from mapbase)

See individual subsystem docs for details. Key DDD bypass flags:

| Address | Name | Description |
|---------|------|-------------|
| `0x20F411F` | `g_ddd_shutdownSkip` | Prevents DDD shutdown on pairing failure |
| `0x20F4120` | `g_ddd_pairingEmu` | Triggers pairing emulation early return |
| `0x20F4126` | `g_ddd_cancelSkip` | Skips pairing cancel handler |
| `0x20F412B` | `g_ddd_emuStatusOverride` | Overrides emulation status check |
| `0x20A4494` | `g_ddd_discMountAllowed` | Allows disc mount (clears mount block) |

## Firmware Coverage

Offsets documented here are for firmware **13.20**. The [firmware table](../../src/main.c) in the payload source has per-version offsets for 7.00–13.60.