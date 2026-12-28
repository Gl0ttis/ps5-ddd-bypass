/*
 * ps5-ddd-bypass — Bypass the detachable disc drive (DDD) pairing
 * requirement on PS5 system software 7.00–13.60.
 *
 * The PS5's detachable BD drive must be "registered" (paired) via PSN
 * before the system will mount any disc media.  On jailbroken consoles
 * the PSN call is unreachable, so the drive shuts down and discs are
 * never read.
 *
 * Requires a Blu-Point jailbreak for early-boot kernel access.
 *
 * This payload writes .bss flags in SceShellCore via
 * kernel_proc_copyin (data-only, no code patching):
 *
 *   1. shutdown_skip  — shutdownDdd() early-return flag
 *   2. pairing_emu    — dddPairingEmu() success flag
 *   3. cancel_skip    — DDD pairing-cancel handler flag
 *   4. emu_chk        — checkDddPairingStatusEmu() override
 *   5. mount_unblock  — clears the AutoMounter disc mount block
 *   6. pairing_done   — marks pairing as completed (survives rest mode)
 *
 * Flags 1–4 make the DDD pairing succeed via emulation.
 * Flag 5 tells the AutoMounter's requestMount() that mounting is
 * allowed, so discs mount immediately without waiting for the
 * on-screen pairing dialog to be dismissed.
 * Flag 6 prevents the "Can't use your disc drive" error after
 * resuming from rest mode — the emu path in DddPairingSync
 * returns before setting this flag, so the resume check fails.
 *
 * After setting flags, the payload:
 *   - Calls DddRequestMount() via ptrace in SceShellCore to mount
 *     any disc already in the drive
 *   - Dismisses the DDD pairing dialog by calling
 *     DialogManager.CloseAndClearAllMenus() via ptrace in SceShellUI
 *
 * The payload auto-detects firmware by checking a signature string at
 * a per-version VA in SceShellCore, then applies the correct offsets.
 *
 * Build:
 *   make PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <machine/reg.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#define SC_ENTRY_OFF    0x80ULL
#define SC_SIG_LEN      16
#define PTRACE_AUTHID   0x4800000000010003ULL

static const uint8_t expected_sig[SC_SIG_LEN] = {
    '[', 'D', 'D', 'D', ']', ' ', 'T', 'h',
    'e', ' ', 'D', 'D', 'D', ' ', 's', 'h'
};

struct fw_entry {
    const char *version;
    uint64_t    sig_va;         /* "[DDD] The DDD sh..." detection string */

    /* .bss flags in SceShellCore (offsets from mapbase, written to 0x01) */
    uint64_t    shutdown_skip;  /* shutdownDdd() early-return flag */
    uint64_t    pairing_emu;    /* dddPairingEmu() success flag          (shutdown_skip + 1) */
    uint64_t    cancel_skip;    /* DDD pairing-cancel handler flag       (shutdown_skip + 7) */
    uint64_t    emu_chk;        /* checkDddPairingStatusEmu() override   (shutdown_skip + 0xC) */
    uint64_t    mount_unblock;  /* dddIsDiscMountBlocked() override (0 = not needed on 7.x) */
    uint64_t    pairing_done;   /* dddPairingCompleted flag (emu path skips it; 0 = skip) */
    uint64_t    mount_trigger;  /* DddRequestMount() code offset */
    uint64_t    smd_close;     /* DialogManager.CloseAndClearAllMenus() in SMD module (0 = skip) */
    uint64_t    smd_accessor;  /* DialogManager.get_Instance() in SMD module */
};

#define FW(ver, sig, base, munblk, pdone, mtrig, smd, smda) \
    { ver, sig, base, base+1, base+7, base+0xC, munblk, pdone, mtrig, smd, smda }

static const struct fw_entry fw_table[] = {
    /*           version  sig_va      base         mount_unblock  pairing_done   mount_trigger  smd_close  smd_accessor */
    /* 7.x */
    FW("7.00",  0x1B09431, 0x1DAA1A9, 0x1D5C3A8, 0,          0x325B30, 0x38B0,  0x7E430),
    FW("7.01",  0x1B09941, 0x1DAA1A9, 0x1D5C3A8, 0,          0x325D3D, 0x38B0,  0x7E430),
    FW("7.20",  0x1B09215, 0x1DAA1A9, 0x1D5C3A8, 0,          0x325D3D, 0x38B0,  0x7E430),
    FW("7.40",  0x1B15FFC, 0x1DB61A9, 0x1D683A8, 0,          0x32A10D, 0x7E730, 0xC50),
    FW("7.60",  0x1B1A3A7, 0x1DBA1A9, 0x1D6C3A8, 0,          0x329F00, 0x7E730, 0xC50),
    FW("7.61",  0x1B1A703, 0x1DBA1A9, 0x1D6C3A8, 0,          0x329F00, 0x7E730, 0xC50),
    /* 8.x */
    FW("8.00",  0x1B81210, 0x1E324D9, 0x1DE4530, 0x1DE451C,  0x33BE59, 0x93620, 0xC50),
    FW("8.20",  0x1B8EFD9, 0x1E3E4D9, 0x1DF0530, 0x1DF051C,  0x33C8E9, 0x94880, 0xC50),
    FW("8.40",  0x1B8E90E, 0x1E3E4D9, 0x1DF0530, 0x1DF051C,  0x33C8E9, 0x94880, 0xC50),
    FW("8.60",  0x1B92E52, 0x1E424D9, 0x1DF4530, 0x1DF451C,  0x33C699, 0x94880, 0xC50),
    /* 9.x */
    FW("9.00",  0x1B9FD5D, 0x1F07ECB, 0x1EB850E, 0x1EB850C,  0x35835C, 0x94F70, 0xC50),
    FW("9.20",  0x1B9FAF2, 0x1F07ECB, 0x1EB850E, 0x1EB850C,  0x358079, 0x94FE0, 0xC50),
    FW("9.40",  0x1BA0192, 0x1F07ECB, 0x1EB850E, 0x1EB850C,  0x358749, 0x94FE0, 0xC50),
    FW("9.60",  0x1BA8B55, 0x1F13EEB, 0x1EC450E, 0x1EC450C,  0x3587B9, 0x94FE0, 0xC50),
    /* 10.x */
    FW("10.00", 0x1BA865F, 0x1F1385D, 0x1EC452C, 0x1EC450D,  0x357860, 0x93B10, 0xC90),
    FW("10.01", 0x1BA83A9, 0x1F1385D, 0x1EC452C, 0x1EC450D,  0x357860, 0x93B10, 0xC90),
    FW("10.20", 0x1BACCDB, 0x1F1B86D, 0x1ECC52C, 0x1ECC50D,  0x357860, 0x93B40, 0xC90),
    FW("10.40", 0x1BACF9D, 0x1F1B89D, 0x1ECC52C, 0x1ECC50D,  0x3578C0, 0x93B40, 0xC90),
    FW("10.60", 0x1BB1272, 0x1F1F89D, 0x1ED052C, 0x1ED050D,  0x359220, 0x93B40, 0xC90),
    /* 11.x */
    FW("11.00", 0x1C3565C, 0x1FAFEEF, 0x1F60494, 0x1F60475,  0x36A4A0, 0x94C50, 0xC90),
    FW("11.20", 0x1C35A63, 0x1FB3EEF, 0x1F64494, 0x1F64475,  0x36A550, 0x93FD0, 0xC50),
    FW("11.40", 0x1C3592F, 0x1FB3EEF, 0x1F64494, 0x1F64475,  0x36B530, 0x93FD0, 0xC50),
    FW("11.60", 0x1C3E7BB, 0x1FBBEEF, 0x1F6C494, 0x1F6C475,  0x36F830, 0x93FD0, 0xC50),
    /* 12.x */
    FW("12.00", 0x1C56C52, 0x1FD804F, 0x1F88494, 0x1F88475,  0x37E3E0, 0x93FD0, 0xC50),
    FW("12.02", 0x1C56FF4, 0x1FD804F, 0x1F88494, 0x1F88475,  0x37E3E0, 0x93FD0, 0xC50),
    FW("12.20", 0x1C56D9E, 0x1FD804F, 0x1F88494, 0x1F88475,  0x37E3E0, 0x93FD0, 0xC50),
    FW("12.40", 0x1C56EE7, 0x1FD804F, 0x1F88494, 0x1F88475,  0x37E3E0, 0x93FD0, 0xC50),
    FW("12.60", 0x1C5FF95, 0x1FE008F, 0x1F90494, 0x1F90475,  0x37EAD0, 0x93FD0, 0xC50),
    FW("12.70", 0x1C5FEA1, 0x1FE008F, 0x1F90494, 0x1F90475,  0x37EAD0, 0x93FD0, 0xC50),
    /* 13.x */
    FW("13.00", 0x1D58BFE, 0x20E811F, 0x2098494, 0x2098475,  0x3BEAA0, 0x93E90, 0xC50),
    FW("13.20", 0x1D61847, 0x20F411F, 0x20A4494, 0x20A4475,  0x3BF2E0, 0x93E90, 0xC50),
    FW("13.40", 0x1D618A4, 0x20F411F, 0x20A4494, 0x20A4475,  0x3BF460, 0x93E90, 0xC50),
    FW("13.42", 0x1D619BA, 0x20F411F, 0x20A4494, 0x20A4475,  0x3BF460, 0x93E90, 0xC50),
    FW("13.60", 0x1D61930, 0x20F411F, 0x20A4494, 0x20A4475,  0x3C0000, 0x94240, 0xC50),
};

#define FW_TABLE_SIZE (sizeof(fw_table) / sizeof(fw_table[0]))

/* ------------------------------------------------------------------ */
/*  Notifications                                                      */
/* ------------------------------------------------------------------ */

typedef struct notify_request {
    char useless[45];
    char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

static void
notify(const char *msg)
{
    notify_request_t req;
    bzero(&req, sizeof(req));
    strncpy(req.message, msg, sizeof(req.message) - 1);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

/* ------------------------------------------------------------------ */
/*  Process helpers                                                    */
/* ------------------------------------------------------------------ */

static int
find_proc_pid(const char *name, pid_t *out)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t sz = 0;

    if (sysctl(mib, 4, NULL, &sz, NULL, 0) != 0 || sz == 0 || sz > 16u << 20)
        return -1;

    char *buf = malloc(sz);
    if (!buf)
        return -1;
    if (sysctl(mib, 4, buf, &sz, NULL, 0) != 0) {
        free(buf);
        return -1;
    }

    pid_t found = -1;
    size_t off = 0;
    while (off + sizeof(struct kinfo_proc) <= sz) {
        struct kinfo_proc *p = (struct kinfo_proc *)(void *)(buf + off);
        size_t rec = p->ki_structsize > 0 ? (size_t)p->ki_structsize : 0;
        if (rec < offsetof(struct kinfo_proc, ki_comm) + sizeof(p->ki_comm) ||
            rec > sz - off)
            break;
        off += rec;
        if (p->ki_pid > 0 &&
            strncmp(p->ki_comm, name, sizeof(p->ki_comm)) == 0) {
            if (found != -1) { free(buf); return -2; }
            found = p->ki_pid;
        }
    }
    free(buf);
    if (found == -1) return -1;
    *out = found;
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Bypass flag writes                                                 */
/* ------------------------------------------------------------------ */

static int
set_byte(pid_t pid, uintptr_t addr, const char *label)
{
    uint8_t cur = 0xFF;
    mdbg_copyout(pid, (intptr_t)addr, &cur, 1);
    if (cur == 0x01) {
        printf("  %s: already set\n", label);
        return 0;
    }

    uint8_t one = 0x01;
    if (kernel_proc_copyin(pid, &one, (intptr_t)addr, 1) != 0) {
        printf("  %s: WRITE FAILED\n", label);
        return -1;
    }

    uint8_t rb = 0xFF;
    mdbg_copyout(pid, (intptr_t)addr, &rb, 1);
    if (rb != 0x01) {
        printf("  %s: readback mismatch (0x%02x)\n", label, rb);
        return -1;
    }

    printf("  %s: OK\n", label);
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Firmware detection                                                 */
/* ------------------------------------------------------------------ */

static const struct fw_entry *
detect_firmware(pid_t pid, uintptr_t mb)
{
    for (size_t i = 0; i < FW_TABLE_SIZE; i++) {
        const struct fw_entry *fw = &fw_table[i];
        if (fw->sig_va == 0)
            continue;

        uint8_t sig[SC_SIG_LEN];
        memset(sig, 0, sizeof(sig));
        if (mdbg_copyout(pid, (intptr_t)(mb + fw->sig_va),
                         sig, sizeof(sig)) != 0)
            continue;
        if (memcmp(sig, expected_sig, SC_SIG_LEN) == 0)
            return fw;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  ptrace-based remote function call (pt_call)                        */
/* ------------------------------------------------------------------ */

static int
priv_ptrace(int req, pid_t pid, caddr_t addr, int data)
{
    pid_t me = getpid();
    uint64_t old = kernel_get_ucred_authid(me);
    if (!old) return -1;
    if (kernel_set_ucred_authid(me, PTRACE_AUTHID)) return -1;
    int ret = (int)__syscall(SYS_ptrace, req, pid, addr, data);
    int se = errno;
    kernel_set_ucred_authid(me, old);
    errno = se;
    return ret;
}

static intptr_t
find_cc_pad(pid_t pid, uintptr_t base)
{
    uint8_t page[4096];
    for (uintptr_t off = 0x80000; off < 0x400000; off += 4096) {
        if (kernel_proc_copyout(pid, (intptr_t)(base + off), page, 4096))
            continue;
        for (int i = 0; i < 4096 - 8; i++) {
            int ok = 1;
            for (int j = 0; j < 8; j++)
                if (page[i + j] != 0xCC) { ok = 0; break; }
            if (ok) return (intptr_t)(base + off + i);
        }
    }
    return 0;
}


/* ------------------------------------------------------------------ */
/*  ptrace remote call: call a function in a stopped process and       */
/*  return its result (RAX).  The process must already be attached.    */
/* ------------------------------------------------------------------ */

static long
pt_call(pid_t pid, intptr_t trap, struct reg *bak, intptr_t fn,
        uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3)
{
    struct reg jmp = *bak;
    uint64_t retaddr = (uint64_t)trap;
    jmp.r_rsp -= 2048;
    jmp.r_rsp &= ~0xFULL;
    jmp.r_rsp -= 8;
    struct ptrace_io_desc iod = {
        .piod_op = PIOD_WRITE_D, .piod_offs = (void *)jmp.r_rsp,
        .piod_addr = &retaddr, .piod_len = 8
    };
    if (priv_ptrace(PT_IO, pid, (caddr_t)&iod, 0)) return -100;
    jmp.r_rip = fn;
    jmp.r_rdi = a0; jmp.r_rsi = a1; jmp.r_rdx = a2; jmp.r_rcx = a3;
    priv_ptrace(PT_SETREGS, pid, (caddr_t)&jmp, 0);

    int status = 0;
    for (int t = 0; t < 100; t++) {
        if (priv_ptrace(PT_CONTINUE, pid, (caddr_t)1, 0) == -1) return -101;
        if (waitpid(pid, &status, 0) < 0) return -102;
        if (!WIFSTOPPED(status)) return -103;
        struct reg ret;
        priv_ptrace(PT_GETREGS, pid, (caddr_t)&ret, 0);
        if (WSTOPSIG(status) == SIGTRAP &&
            ((uint64_t)ret.r_rip == (uint64_t)trap ||
             (uint64_t)ret.r_rip == (uint64_t)trap + 1))
            return (long)ret.r_rax;
    }
    return -104;
}

/* ------------------------------------------------------------------ */
/*  Mount trigger: ptrace-call DddRequestMount() in SceShellCore.     */
/* ------------------------------------------------------------------ */

static long
trigger_mount(pid_t pid, intptr_t mb, uint64_t offset)
{
    intptr_t trap = find_cc_pad(pid, (uintptr_t)mb);
    if (!trap) return -1;
    if (priv_ptrace(PT_ATTACH, pid, 0, 0) == -1) return -2;
    if (waitpid(pid, NULL, 0) == -1) {
        priv_ptrace(PT_DETACH, pid, 0, 0);
        return -3;
    }
    struct reg bak;
    if (priv_ptrace(PT_GETREGS, pid, (caddr_t)&bak, 0)) {
        priv_ptrace(PT_DETACH, pid, 0, 0);
        return -4;
    }
    long r = pt_call(pid, trap, &bak, mb + (intptr_t)offset, 0, 0, 0, 0);
    printf("  mount: DddRequestMount() = 0x%lx\n", r);
    priv_ptrace(PT_SETREGS, pid, (caddr_t)&bak, 0);
    priv_ptrace(PT_DETACH, pid, 0, 0);
    return r;
}

/* ------------------------------------------------------------------ */
/*  Dialog dismiss: find the SystemModalDialog Mono AOT module in      */
/*  SceShellUI, get the DialogManager singleton via its per-firmware    */
/*  accessor, and call CloseAndClearAllMenus() to tear down the DDD    */
/*  pairing dialog scene.                                              */
/* ------------------------------------------------------------------ */

#define SMD_MODULE      "Sce.Vsh.ShellUI.SystemModalDialog.dll.sprx"

static int
dismiss_dialog(pid_t sui, uint64_t smd_close, uint64_t smd_accessor)
{
    uint32_t smd_handle = 0;
    if (kernel_dynlib_handle(sui, SMD_MODULE, &smd_handle) != 0) {
        puts("  dismiss: SystemModalDialog module not found");
        return -1;
    }
    intptr_t smd_mb = kernel_dynlib_mapbase_addr(sui, smd_handle);
    if (smd_mb <= 0) return -1;
    printf("  dismiss: SMD module at 0x%lx (handle %u)\n",
           (unsigned long)smd_mb, smd_handle);

    intptr_t base = kernel_dynlib_mapbase_addr(sui, 0);
    intptr_t trap = find_cc_pad(sui, (uintptr_t)base);
    if (!trap) return -2;

    if (priv_ptrace(PT_ATTACH, sui, 0, 0) == -1) return -3;
    if (waitpid(sui, NULL, 0) == -1) {
        priv_ptrace(PT_DETACH, sui, 0, 0);
        return -4;
    }
    struct reg bak;
    if (priv_ptrace(PT_GETREGS, sui, (caddr_t)&bak, 0)) {
        priv_ptrace(PT_DETACH, sui, 0, 0);
        return -5;
    }

    long dm = pt_call(sui, trap, &bak, smd_mb + (intptr_t)smd_accessor, 0, 0, 0, 0);
    if (dm <= 0) {
        printf("  dismiss: DialogManager accessor returned 0x%lx\n", dm);
        priv_ptrace(PT_SETREGS, sui, (caddr_t)&bak, 0);
        priv_ptrace(PT_DETACH, sui, 0, 0);
        return -6;
    }
    printf("  dismiss: DialogManager at 0x%lx\n", dm);

    long r = pt_call(sui, trap, &bak, smd_mb + (intptr_t)smd_close,
                     (uint64_t)dm, 0, 0, 0);
    printf("  dismiss: CloseAndClearAllMenus() = 0x%lx\n", r);

    priv_ptrace(PT_SETREGS, sui, (caddr_t)&bak, 0);
    priv_ptrace(PT_DETACH, sui, 0, 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/*  main                                                               */
/* ------------------------------------------------------------------ */

int
main(void)
{
    puts("ps5-ddd-bypass v" VERSION);

    /* ---- find SceShellCore ---- */
    pid_t sc_pid = -1;
    if (find_proc_pid("SceShellCore", &sc_pid) != 0) {
        puts("ABORT: SceShellCore not found");
        return 1;
    }
    printf("SceShellCore pid=%d\n", (int)sc_pid);

    intptr_t mb = kernel_dynlib_mapbase_addr(sc_pid, 0);
    intptr_t entry = kernel_dynlib_entry_addr(sc_pid, 0);
    if (mb <= 0 || entry != mb + (intptr_t)SC_ENTRY_OFF) {
        printf("ABORT: mapbase validation (mb=0x%llx entry=0x%llx)\n",
               (unsigned long long)(uintptr_t)mb,
               (unsigned long long)(uintptr_t)entry);
        return 1;
    }
    printf("mapbase=0x%llx\n", (unsigned long long)(uintptr_t)mb);

    const struct fw_entry *fw = detect_firmware(sc_pid, (uintptr_t)mb);
    if (!fw) {
        puts("ABORT: firmware not recognized (unsupported version?)");
        return 1;
    }
    printf("firmware %s detected\n\n", fw->version);

    /* ---- write bypass flags ---- */
    int err = 0;
    err |= set_byte(sc_pid, (uintptr_t)mb + fw->shutdown_skip, "shutdownDdd skip");
    err |= set_byte(sc_pid, (uintptr_t)mb + fw->pairing_emu,   "pairing emulation");
    err |= set_byte(sc_pid, (uintptr_t)mb + fw->cancel_skip,   "pairing cancel skip");
    err |= set_byte(sc_pid, (uintptr_t)mb + fw->emu_chk,       "emu status override");

    if (fw->mount_unblock)
        err |= set_byte(sc_pid, (uintptr_t)mb + fw->mount_unblock,
                         "disc mount unblock");

    if (fw->pairing_done)
        err |= set_byte(sc_pid, (uintptr_t)mb + fw->pairing_done,
                         "pairing completed");

    if (err) {
        puts("\nFAILED: one or more writes did not succeed");
        return 1;
    }
    puts("\nbypass flags written OK");

    /* ---- trigger disc mount for discs already in the drive ---- */
    if (fw->mount_trigger) {
        puts("\ntriggering disc mount...");
        long mr = trigger_mount(sc_pid, mb, fw->mount_trigger);
        if (mr == (long)0x80F40058) {
            puts("\nFAILED: drive was shut down before the bypass could prevent it");
            puts("Reboot, re-run Blu-Point, and launch this payload while the pairing dialog is on screen.");
            notify("DDD bypass: drive shut down \xE2\x80\x94 reboot & re-run Blu-Point");
            return 1;
        }
    }

    /* ---- dismiss pairing dialog via SceShellUI ---- */
    if (fw->smd_close) {
        pid_t sui_pid = -1;
        if (find_proc_pid("SceShellUI", &sui_pid) == 0) {
            puts("\ndismissing dialog...");
            dismiss_dialog(sui_pid, fw->smd_close, fw->smd_accessor);
        }
    }

    puts("\nSUCCESS: DDD bypass active");
    notify("DDD bypass: active");
    return 0;
}
