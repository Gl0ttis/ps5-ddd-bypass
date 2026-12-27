# AutoMounter Error Codes

> Part of the [AutoMounter Documentation](README.md) | Source: [PS5 Developer Wiki — Error Codes](https://www.psdevwiki.com/ps5/Talk:Error_Codes)

This reference covers all system error codes relevant to the AutoMounter subsystem and related disc/drive operations, extracted from the PS5 SDK error code definitions.

## Error Code Format

PS5 error codes are 32-bit signed integers where the high bit indicates an error. The upper bytes encode the subsystem:

```
0x80F4xxxx — SCE_AUTO_MOUNTER_ERROR  (AutoMounter in SceShellCore)
0x800F14xx — SCE_SBL_ERROR_DDD       (Secure Boot Loader DDD subsystem)
0x801809xx — SCE_UPDATER_CORE_ERROR_BD_FW (BD drive firmware updater)
0x811400xx — SCE_DISC_PLAYER_ERROR   (Blu-ray/DVD disc player)
```

---

## SCE_AUTO_MOUNTER_ERROR (0x80F4xxxx)

The primary AutoMounter error range. These are returned by functions in the `_AutoMounter` namespace within SceShellCore.

### General Errors

| Code | Name | Description | Used in |
|------|------|-------------|---------|
| `0x80F40001` | `NOMEM` | Memory allocation failure | [disc-handler](disc-handler.md) — `MountCd9660` malloc fail |
| `0x80F40002` | `INVAL` | Invalid argument (e.g., unknown device path) | [disc-handler](disc-handler.md) — `RequestMount` unrecognized device; [infrastructure](infrastructure.md) — `RequestExtStorageUnmount` with deviceId 0 |
| `0x80F40003` | `BUSY` | Resource busy | |
| `0x80F40004` | `NOENT` | No such entry / not found | |
| `0x80F40005` | `NOTSUP` | Operation not supported | [ddd-pairing](ddd-pairing.md) — `DddCheckAvailable` ICC reports drive unsupported |
| `0x80F40006` | `IO` | I/O error | |
| `0x80F40007` | `NODEV` | No such device | |
| `0x80F40008` | `SRCH` | Search/lookup failed | |
| `0x80F40009` | `STATUS` | Status error | |
| `0x80F4000A` | `NXIO` | No such device or address | |
| `0x80F4000B` | `IO_MNT` | I/O error during mount | |
| `0x80F4000C` | `INVAL_MNT` | Invalid mount parameters | |
| `0x80F4000D` | `LOGIC` | Logic error (internal) | |
| `0x80F40014` | `EACCES` | Permission denied | |
| `0x80F40015` | `ENFILE` | Too many open files | |
| `0x80F40016` | `BADF` | Bad file descriptor | |

### USB External Storage Errors

See also: [USB Handler](usb-handler.md)

| Code | Name | Description |
|------|------|-------------|
| `0x80F4000E` | `EXT_USB1` | USB external storage error 1 |
| `0x80F4000F` | `EXT_USB2` | USB external storage error 2 |
| `0x80F40010` | `EXT_USB3` | USB external storage error 3 |
| `0x80F40011` | `EXT_USB4` | USB external storage error 4 |
| `0x80F40012` | `EXT_USB7` | USB external storage error 7 |
| `0x80F40013` | `EXT_USB9` | USB external storage error 9 |
| `0x80F4001F` | `EXT_USB10` | USB external storage error 10 |
| `0x80F40017` | `SMALL_CAPACITY` | USB device capacity too small |
| `0x80F40018` | `LOW_THROUGHPUT` | USB device throughput too low (not USB 3.0) |
| `0x80F4005A` | `USB_CONNECTION_COUNT_EXCEEDING` | Too many USB devices connected |

### Mount Errors

| Code | Name | Description | Used in |
|------|------|-------------|---------|
| `0x80F40019` | `MOUNT_POINT_BUSY` | Mount point already in use | |
| `0x80F40020` | `MOUNT_EINVAL` | Invalid mount (nmount() failure) | [disc-handler](disc-handler.md) — BD emulator mount result flag not 1 |
| `0x80F40021` | `MOUNT_EIO` | I/O error during mount | |
| `0x80F40022` | `MOUNT_ENXIO` | Mount target device not found | |
| `0x80F40023` | `MOUNT_EAUTH` | Mount authentication failure | |

### Format / Encryption Errors

| Code | Name | Description |
|------|------|-------------|
| `0x80F4001A` | `INVALID_FORMAT_NG_ENCRYPT` | Bad format, encryption failure |
| `0x80F4001B` | `INVALID_FORMAT_NO_ENCRYPT` | Bad format, not encrypted |
| `0x80F4001C` | `INVALID_FORMAT` | Invalid filesystem format |
| `0x80F40029` | `INVALID_FORMAT_NG_ENCRYPT2` | Bad format, encryption failure (variant) |
| `0x80F40044` | `CORRUPT_FORMAT_VERSION` | Format version data corrupt |
| `0x80F40025` | `NG_ENCRYPT_INTERMEDIATE_HUB` | Encryption failure via intermediate hub |
| `0x80F40027` | `NG_ENCRYPT_CAPACITY_OUT_OF_RANGE` | Encrypted device capacity out of range |
| `0x80F40028` | `NG_ENCRYPT_NOT_USB30` | Encryption requires USB 3.0 |

### HDD / General Storage Errors

| Code | Name | Description |
|------|------|-------------|
| `0x80F4001D` | `ILLEGALLY_EJECTED` | Device was removed without unmounting |
| `0x80F4001E` | `NEWER_HDD_FORMAT_VERSION` | HDD formatted by newer firmware |
| `0x80F40024` | `NO_DISC` | No disc in drive |
| `0x80F40026` | `PROTECTED` | Device is write-protected |
| `0x80F40030` | `SUSRES_BUSY` | Suspend/resume in progress |
| `0x80F40031` | `HDD_UNAVAILABLE` | HDD not available |
| `0x80F4004E` | `USER_CANCELLED` | User cancelled the operation |

### M.2 NVMe SSD Errors

See also: [M.2 Handler](m2-handler.md)

| Code | Name | Description |
|------|------|-------------|
| `0x80F40032` | `M2_UNFORMATTED` | M.2 SSD not formatted |
| `0x80F40033` | `M2_FORMAT_REQUESTED` | M.2 format in progress |
| `0x80F40034` | `M2_MOUNT_DISABLED` | M.2 mounting disabled |
| `0x80F40035` | `M2_DIRTY` | M.2 has dirty filesystem |
| `0x80F40036` | `M2_GREATER_FORMAT_VERSION` | M.2 format version too new |
| `0x80F40037` | `M2_INADEQUATE_CAPABILITY_LINK_TYPE` | M.2 PCIe link type unsupported |
| `0x80F40038` | `M2_INADEQUATE_CAPABILITY_CAPACITY` | M.2 capacity below minimum (250 GB) |
| `0x80F40039` | `M2_INADEQUATE_CAPABILITY_THERMAL_INFO` | M.2 thermal data unavailable |
| `0x80F4003A` | `M2_DENIED_DEVICE` | M.2 device on deny list |
| `0x80F4003B` | `M2_ALLOWED_DEVICE` | M.2 device explicitly allowed |
| `0x80F4003C` | `M2_QAC_NOT_RECOMMENDED` | M.2 not recommended (QA check) |
| `0x80F4003D` | `M2_IMPROPER_UNMOUNT` | M.2 was not cleanly unmounted |
| `0x80F4003E` | `M2_NO_ENCRYPTION_KEY` | M.2 encryption key missing |
| `0x80F4003F` | `M2_WRONG_ENCRYPTION_KEY` | M.2 encryption key mismatch |
| `0x80F40040` | `M2_FSCK_REQUESTED` | M.2 filesystem check requested |
| `0x80F40041` | `M2_FSCK_FAILED` | M.2 filesystem check failed |
| `0x80F40042` | `M2_INADEQUATE_CAPABILITY_BAR_TYPE` | M.2 PCIe BAR type unsupported |
| `0x80F40043` | `M2_NO_METADATA_DEVICE_FILE` | M.2 metadata device file missing |
| `0x80F40045` | `M2_INADEQUATE_CAPABILITY_NOT_SUPPORT_512_LBA_SIZE` | M.2 does not support 512-byte LBA |
| `0x80F40046` | `M2_INADEQUATE_CAPABILITY_NVME_ATTACH_FAILURE` | M.2 NVMe attach failed |
| `0x80F40047` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_LINK_TYPE` | M.2 link type check failed at mount |
| `0x80F40048` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_BAR_TYPE` | M.2 BAR type check failed at mount |
| `0x80F40049` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_NOT_SUPPORT_512_LBA_SIZE` | M.2 LBA check failed at mount |
| `0x80F4004A` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_NOT_512_LBA_SIZE` | M.2 LBA size not 512 at mount |
| `0x80F4004B` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_NVME_ATTACH_FAILURE` | M.2 NVMe attach failed at mount |
| `0x80F4004C` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_CAPACITY` | M.2 capacity check failed at mount |
| `0x80F4004D` | `M2_INADEQUATE_CAPABILITY_AT_MOUNT_THERMAL_INFO` | M.2 thermal check failed at mount |
| `0x80F4005D` | `M2_CORRUPT_UNIQUE_ID` | M.2 unique ID data corrupt |

### DDD (Detachable Disc Drive) Errors

See also: [DDD Pairing](ddd-pairing.md)

These are the AutoMounter-level DDD errors, returned by the DDD pairing flow in SceShellCore. For the lower-level SBL DDD errors from the security processor, see [SCE_SBL_ERROR_DDD](#sce_sbl_error_ddd-0x800f14xx) below.

| Code | Name | Description | Used in |
|------|------|-------------|---------|
| `0x80F4004F` | `DDD_PAIRING_REQUESTED` | DDD pairing has been initiated | |
| `0x80F40050` | `DDD_UNPAIRING_REQUESTED` | DDD unpairing has been initiated | |
| `0x80F40051` | `DDD_INADEQUATE_PAIRING_STATUS` | DDD pairing status insufficient | |
| `0x80F40058` | `DDD_UNUSABLE` | DDD drive is unusable (not paired) | [ddd-pairing](ddd-pairing.md) — `RequestMount` returns this when `g_ddd_discMountAllowed == 0`; [infrastructure](infrastructure.md) — handled as "mount blocked" |
| `0x80F40059` | `DDD_FACTORY_PAIRING_REQUESTED` | Factory DDD pairing initiated | |
| `0x80F4005B` | `DDD_MOUNT_BLOCKED` | DDD mount explicitly blocked | [infrastructure](infrastructure.md) — handled as "not found" in IPC |
| `0x80F4005C` | `DISC_DRIVE_LOADING` | Disc drive still loading/spinning up | [infrastructure](infrastructure.md) — sets `isMounting` flag |

### DDD Network / HTTP Errors

Returned during DDD pairing when communicating with Sony's pairing server over PSN.

| Code | Name | Description |
|------|------|-------------|
| `0x80F40052` | `NOT_IPOBTAINED` | No network connection (IP not obtained) |
| `0x80F40053` | `HTTP_CLIENT_ERROR` | HTTP 4xx from pairing server |
| `0x80F40054` | `HTTP_SERVER_ERROR` | HTTP 5xx from pairing server |
| `0x80F40055` | `HTTP_UNEXPECTED_ERROR` | Unexpected HTTP error |
| `0x80F40056` | `INVALID_CONSOLE_TOKEN` | Console PSN token invalid/expired |
| `0x80F40057` | `HTTP_TIMEOUT` | HTTP request to pairing server timed out |

---

## SCE_SBL_ERROR_DDD (0x800F14xx)

Secure Boot Loader errors from the DDD subsystem. These originate from the security processor during DDD pairing authentication and key exchange — they are lower-level than the AutoMounter DDD errors above.

See also: [DDD Pairing](ddd-pairing.md)

| Code | Name | Description |
|------|------|-------------|
| `0x800F1401` | `EPERM` | Permission denied |
| `0x800F1402` | `ENOENT` | No such entry |
| `0x800F1403` | `ESRCH` | Search failed |
| `0x800F1404` | `EINTR` | Interrupted |
| `0x800F1405` | `EIO` | I/O error |
| `0x800F1408` | `ENOEXEC` | Not executable |
| `0x800F140B` | `EAGAIN` | Try again |
| `0x800F140C` | `ENOMEM` | Out of memory |
| `0x800F140D` | `EACCES` | Access denied |
| `0x800F140E` | `EFAULT` | Bad address |
| `0x800F1410` | `EBUSY` | Busy |
| `0x800F1411` | `EEXIST` | Already exists |
| `0x800F1413` | `ENODEV` | No such device |
| `0x800F1416` | `EINVAL` | Invalid argument |
| `0x800F141C` | `ENOSPC` | No space |
| `0x800F1422` | `ERANGE` | Out of range |
| `0x800F1423` | `EFMT` | Format error |
| `0x800F1424` | `ESIGN` | Signature verification failed |
| `0x800F1425` | `ENOTSUP` | Not supported |
| `0x800F1426` | `EDATA` | Data error |
| `0x800F1427` | `ETIMEDOUT` | Timed out |
| `0x800F1428` | `ESTAT` | Status error |
| `0x800F1429` | `ESTACK` | Stack error |
| `0x800F142A` | `ENEEDAUTH` | Authentication required |
| `0x800F142B` | `EBADMSG` | Bad message |
| `0x800F142C` | `EREVOKED` | Key/certificate revoked |
| `0x800F142D` | `ENOATTR` | Attribute not found |
| `0x800F142E` | `EVER` | Version error |
| `0x800F142F` | `EPLATFORM` | Platform mismatch |
| `0x800F1430` | `EPOWER` | Power error |
| `0x800F1431` | `ECLOCK` | Clock error |
| `0x800F1432` | `ENOTINITIALIZED` | Not initialized |
| `0x800F1433` | `EXPIRED` | Expired |
| `0x800F1434` | `EFORMAT` | Format error |
| `0x800F1435` | `EAUTHFAIL` | Authentication failed |
| `0x800F1436` | `KEY_DIFFER` | Key mismatch |
| `0x800F1437` | `ESYSVER` | System version error |
| `0x800F1438` | `ESYSEXVER` | System extended version error |
| `0x800F1439` | `EPURPOSE` | Purpose mismatch |
| `0x800F143A` | `EPATH` | Path error |
| `0x800F143B` | `EMODE` | Mode error |
| `0x800F143C` | `EQAF` | QA flag error |
| `0x800F143D` | `UNOPENED_LICENSE` | License not opened |
| `0x800F143E` | `NOT_PAIRED` | Drive not paired to console |

---

## SCE_UPDATER_CORE_ERROR_BD_FW (0x801809xx)

Blu-ray drive firmware update errors. These occur during BD drive firmware updates and include DDD-specific conditions that can block the update.

| Code | Name | Description |
|------|------|-------------|
| `0x801809A0` | `GENERAL` | General BD firmware update error |
| `0x801809A1` | `NOMEM` | Out of memory |
| `0x801809A2` | `OPEN` | Failed to open drive |
| `0x801809A3` | `SEND` | Failed to send firmware data |
| `0x801809A4` | `WRONG_FORMAT` | Firmware file format incorrect |
| `0x801809A5` | `INVALID` | Invalid firmware data |
| `0x801809A6` | `TIMEOUT` | Firmware update timed out |
| `0x801809A7` | `REQ_INCOMPLETE` | Update request incomplete |
| `0x801809A8` | `NO_DRIVE` | No BD drive found |
| `0x801809A9` | `UNKNOWN_DRIVE` | Unrecognized BD drive model |
| `0x801809AA` | `NO_FILE` | Firmware file not found |
| `0x801809AB` | `OPEN_FW` | Failed to open firmware file |
| `0x801809AC` | `STAT_FW` | Failed to stat firmware file |
| `0x801809AD` | `READ_FW` | Failed to read firmware file |
| `0x801809AE` | `LOW_VERSION` | Firmware version too low |
| `0x801809C0` | `SK_SEQ_ERROR` | SCSI sense key: sequence error |
| `0x801809C1` | `SK_INVALID_COMMAND` | SCSI sense key: invalid command |
| `0x801809C2` | `SK_INVALID_PARAM` | SCSI sense key: invalid parameter |
| `0x801809C3` | `SK_INVALID_VERSION` | SCSI sense key: invalid version |
| `0x801809C4` | `SK_UNIT_FAILURE` | SCSI sense key: unit failure |
| `0x801809C5` | `SK_NOT_READY` | SCSI sense key: not ready |
| `0x801809C6` | `SK_IN_PROGRESS` | SCSI sense key: update in progress |
| `0x801809C7` | `SK_MEDIUM_NOT_PRESENT` | SCSI sense key: no medium |
| `0x801809C8` | `SK_GENERAL` | SCSI sense key: general error |
| `0x801809C9` | `DDD_IS_ATTACHED` | DDD is attached (blocks FW update) |
| `0x801809CA` | `DDD_POWER_STATE` | DDD power state invalid for FW update |
| `0x801809CB` | `SK_IN_PROGRESS_RETRY` | SCSI sense key: in progress (retry) |

---

## SCE_DISC_PLAYER_ERROR (0x811400xx)

Disc player errors for Blu-ray, DVD, and CD playback. These cover copy protection systems (AACS, HDCP, CSS, CPRM), disc authentication, and content playback.

### AACS (Advanced Access Content System)

| Code | Name | Description |
|------|------|-------------|
| `0x81140000` | `AACS_HOST_REVOCATION` | Host key revoked by AACS |
| `0x81140001` | `AACS_DRIVE_REVOCATION` | Drive key revoked by AACS |
| `0x81140002` | `AACS_CONTENTS_REVOCATION` | Content revoked by AACS |
| `0x81140003` | `AACS_GET_KEY_FAILED` | AACS key retrieval failed |
| `0x81140004` | `AACS_NOT_AACS` | Disc is not AACS protected |
| `0x81140005` | `AACS_NO_FILE` | AACS data file missing |
| `0x81140006` | `AACS_DRIVE` | AACS drive error |
| `0x81140007` | `AACS_DRL` | AACS Drive Revocation List error |
| `0x81140008` | `AACS_CRL` | AACS Content Revocation List error |
| `0x81140009` | `AACS_DRL_TRM` | AACS DRL TRM error |
| `0x8114000A` | `AACS_CRL_TRM` | AACS CRL TRM error |
| `0x8114000B` | `AACS_MKBTYPE` | AACS MKB type error |
| `0x8114000C` | `AACS_EX_TITLE_PLAY` | AACS extended title play error |
| `0x8114000D` | `AACS_DOT` | AACS DOT error |
| `0x8114000E` | `AACS_VERIFY` | AACS verification failed |
| `0x81140091` | `AACS_KEY_NOT_ENTRY` | AACS key not in entry table |
| `0x81140092` | `AACS_ONLINE_STATUS_INVALID` | AACS online status invalid |
| `0x811400CE` | `AACS_MEDIA_REVOCATION` | AACS media key revoked |

### HDCP (High-bandwidth Digital Content Protection)

| Code | Name | Description |
|------|------|-------------|
| `0x8114000F` | `HDCP_REVOCATION` | HDCP key revoked |
| `0x81140010` | `HDCP_INVALID_KSV` | HDCP KSV invalid |
| `0x81140011` | `HDCP_VERIFY_SRM` | HDCP SRM verification failed |

### CSS (Content Scramble System — DVD)

| Code | Name | Description |
|------|------|-------------|
| `0x81140012` | `CSS_DRIVE` | CSS drive error |
| `0x81140013` | `CSS_DISCKEY` | CSS disc key error |
| `0x81140014` | `CSS_INVALID_REGION` | CSS region code mismatch |
| `0x81140015` | `CSS_TITLEKEY` | CSS title key error |
| `0x81140016` | `CSS_DECRYPT` | CSS decryption failed |
| `0x81140017` | `CSS_DEADCOPYDISC` | CSS dead copy disc detected |

### CPRM (Content Protection for Recordable Media)

| Code | Name | Description |
|------|------|-------------|
| `0x81140018` | `CPRM_DRIVE` | CPRM drive error |
| `0x81140019` | `CPRM_DEVICEKEY` | CPRM device key error |
| `0x8114001A` | `CPRM_DECRYPT` | CPRM decryption failed |

### General Disc Player Errors

| Code | Name | Description |
|------|------|-------------|
| `0x8114001B` | `CPS_ERROR` | Content Protection System error |
| `0x8114001C` | `INVALID_FORMAT` | Invalid disc format |
| `0x8114001D` | `INVALID_TVSYSTEM_PAL` | PAL region TV system mismatch |
| `0x8114001E` | `INVALID_TVSYSTEM_NTSC` | NTSC region TV system mismatch |
| `0x8114001F` | `INVALID_REGION` | Invalid disc region |
| `0x81140020` | `INVALID_TITLE` | Invalid title on disc |
| `0x81140021` | `ERROR_STOP` | Playback error stop |
| `0x81140022` | `UNEXPECTED_ERROR` | Unexpected playback error |
| `0x81140023` | `HDD_FULL` | HDD full during disc operation |
| `0x81140024` | `MV_EXT_OUTPUT` | Macrovision external output error |
| `0x81140025` | `AUDWM_NHU` | Audio watermark NHU error |
| `0x81140090` | `AUDWM_TS` | Audio watermark TS error |
| `0x8114008E` | `DECODER_RES_ACQUIRE_FAIL` | Decoder resource acquisition failed |
| `0x8114008F` | `DECODER_RES_RELEASE_REQ` | Decoder resource release requested |
| `0x81140093` | `DISC_EJECTED_UI_NOT_START` | Disc ejected before UI started |
| `0x811400A1` | `INVALID_CATEGORY` | Invalid disc category |
| `0x811400CF` | `PASSCODE_INCORRECT` | Parental control passcode incorrect |

---

## Miscellaneous Related Errors

Error codes in other subsystems that reference disc drive or AutoMounter operations.

| Code | Name | Description |
|------|------|-------------|
| `0x80190044` | `SCE_SAFEMODE_ERROR_GET_BD_DRIVE_INFO` | SafeMode failed to get BD drive info |
| `0x80190045` | `SCE_SAFEMODE_ERROR_GET_DETACHABLE_DISC_DRIVE_INFO` | SafeMode failed to get DDD info |
| `0x80940013` | `SCE_LNC_UTIL_ERROR_OPTICAL_DISC_DRIVE` | Launch & Close utility disc drive error |
| `0x80A4002A` | `SCE_PROCESS_STARTER_ERROR_ACTIVATE_DISC_PLAYER` | Process starter failed to activate disc player |

---

## Quick Lookup by Code

Error codes referenced in the DDD bypass payload and AutoMounter documentation:

| Code | Symbol | Context |
|------|--------|---------|
| `0x80F40001` | `NOMEM` | [disc-handler](disc-handler.md): `MountCd9660` malloc failure |
| `0x80F40002` | `INVAL` | [disc-handler](disc-handler.md): `RequestMount` unknown device; [infrastructure](infrastructure.md): `RequestExtStorageUnmount` bad deviceId |
| `0x80F40005` | `NOTSUP` | [ddd-pairing](ddd-pairing.md): `DddCheckAvailable` returns this when ICC says drive is unsupported |
| `0x80F40020` | `MOUNT_EINVAL` | [disc-handler](disc-handler.md): BD emulator mount failed (result flag != 1) |
| `0x80F40058` | `DDD_UNUSABLE` | [ddd-pairing](ddd-pairing.md): `RequestMount` when `g_ddd_discMountAllowed == 0` — **the error the DDD bypass prevents** |
| `0x80F4005B` | `DDD_MOUNT_BLOCKED` | [infrastructure](infrastructure.md): IPC handler reports "not found" |
| `0x80F4005C` | `DISC_DRIVE_LOADING` | [infrastructure](infrastructure.md): sets `isMounting` flag while drive spins up |
| `0x800F143E` | `SBL_DDD_NOT_PAIRED` | SBL-level error when drive is not paired — precursor to `0x80F40058` |
