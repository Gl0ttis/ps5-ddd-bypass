/*
 * ps5-ddd-bypass — Bypass the detachable disc drive (DDD) pairing
 * requirement on PS5 system software 7.00–13.60.
 *
 * The PS5's detachable BD drive must be "registered" (paired) via PSN
 * before the system will mount any disc media.  On jailbroken consoles
 * the PSN call is unreachable, so the drive shuts down and discs are
 * never read.
 *
 * This payload writes four .bss bytes in SceShellCore via
 * kernel_proc_copyin (data-only, no code patching):
 *
 *   1. Skip gate 1  — shutdownDdd() early-return flag       (gate1).
 *   2. Skip gate 2  — DDD pairing-cancel handler flag       (gate1 + 7).
 *   3. EMU flag     — dddPairingEmu() success flag          (gate1 + 1).
 *   4. EMU chk      — checkDddPairingStatusEmu() override   (gate1 + 0xC).
 *
 * After the flags are set the payload auto-dismisses the on-screen
 * pairing dialog.  It locates the AutoMounterWrapper Mono AOT module
 * inside SceShellUI at runtime (by scanning loaded modules for a known
 * string, then finding the method-trampoline table), and pt_calls
 * candidate IPMI-bridge methods until one triggers the pairing flow.
 * With the bypass flags in place the pairing succeeds via emulation,
 * the IPMI response reaches SceShellUI's BootManager, and the dialog
 * closes — no controller input required.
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
    uint64_t    sig_va;
    uint64_t    gate1;
};

static const struct fw_entry fw_table[] = {
    /* 7.x */
    { "7.00",  0x1B09431, 0x1DAA1A9 },
    { "7.01",  0x1B09941, 0x1DAA1A9 },
    { "7.20",  0x1B09215, 0x1DAA1A9 },
    { "7.40",  0x1B15FFC, 0x1DB61A9 },
    { "7.60",  0x1B1A3A7, 0x1DBA1A9 },
    { "7.61",  0x1B1A703, 0x1DBA1A9 },
    /* 8.x */
    { "8.00",  0x1B81210, 0x1E324D9 },
    { "8.20",  0x1B8EFD9, 0x1E3E4D9 },
    { "8.40",  0x1B8E90E, 0x1E3E4D9 },
    { "8.60",  0x1B92E52, 0x1E424D9 },
    /* 9.x */
    { "9.00",  0x1B9FD5D, 0x1F07ECB },
    { "9.20",  0x1B9FAF2, 0x1F07ECB },
    { "9.40",  0x1BA0192, 0x1F07ECB },
    { "9.60",  0x1BA8B55, 0x1F13EEB },
    /* 10.x */
    { "10.00", 0x1BA865F, 0x1F1385D },
    { "10.01", 0x1BA83A9, 0x1F1385D },
    { "10.20", 0x1BACCDB, 0x1F1B86D },
    { "10.40", 0x1BACF9D, 0x1F1B89D },
    { "10.60", 0x1BB1272, 0x1F1F89D },
    /* 11.x */
    { "11.00", 0x1C3565C, 0x1FAFEEF },
    { "11.20", 0x1C35A63, 0x1FB3EEF },
    { "11.40", 0x1C3592F, 0x1FB3EEF },
    { "11.60", 0x1C3E7BB, 0x1FBBEEF },
    /* 12.x */
    { "12.00", 0x1C56C52, 0x1FD804F },
    { "12.02", 0x1C56FF4, 0x1FD804F },
    { "12.20", 0x1C56D9E, 0x1FD804F },
    { "12.40", 0x1C56EE7, 0x1FD804F },
    { "12.60", 0x1C5FF95, 0x1FE008F },
    { "12.70", 0x1C5FEA1, 0x1FE008F },
    /* 13.x */
    { "13.00", 0x1D58BFE, 0x20E811F },
    { "13.20", 0x1D61847, 0x20F411F },
    { "13.60", 0x1D61930, 0x20F411F },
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
/*  Auto-dismiss: find the SystemModalDialog Mono AOT module in        */
/*  SceShellUI and call RequestToClose to close the DDD dialog         */
/*  through the proper RNPS lifecycle.  The method index (68) is       */
/*  resolved from .NET metadata embedded in the module.                */
/* ------------------------------------------------------------------ */

#define SMD_SIG         "OnSystemModalDialogClose"
#define SMD_SIG_LEN     24
#define SMD_SIG_VA      0x1E48F9
#define SMD_CLOSE_IDX   68          /* RequestToClose MethodDef index */

static intptr_t
resolve_trampoline(pid_t pid, intptr_t mb, uint64_t tramp_va, int index)
{
    uint8_t tramp[5];
    if (kernel_proc_copyout(pid, mb + tramp_va + index * 5, tramp, 5) ||
        tramp[0] != 0xE8)
        return 0;
    int32_t disp; memcpy(&disp, tramp + 1, 4);
    return mb + tramp_va + index * 5 + 5 + disp;
}

static uint64_t
find_trampoline_table(pid_t pid, intptr_t mb,
                      uint64_t scan_start, uint64_t scan_end)
{
    uint8_t page[4096];
    for (uintptr_t scan = scan_start; scan < scan_end; scan += 4096) {
        if (kernel_proc_copyout(pid, mb + scan, page, 4096))
            continue;
        for (int i = 0; i < 4096 - 25; i++) {
            if (page[i] == 0xE8 && page[i+5] == 0xE8 &&
                page[i+10] == 0xE8 && page[i+15] == 0xE8 &&
                page[i+20] == 0xE8) {
                uint64_t tva = scan + i;
                while (tva > scan_start) {
                    uint8_t b;
                    if (kernel_proc_copyout(pid, mb + tva - 5, &b, 1) ||
                        b != 0xE8)
                        break;
                    tva -= 5;
                }
                return tva;
            }
        }
    }
    return 0;
}

static int
dismiss_dialog(pid_t sui)
{
    /* Find SystemModalDialog module by its unique string */
    intptr_t smd_mb = 0;
    for (unsigned int h = 0; h < 2000 && !smd_mb; h++) {
        intptr_t mb = kernel_dynlib_mapbase_addr(sui, h);
        if (mb <= 0) continue;
        char buf[SMD_SIG_LEN + 1];
        memset(buf, 0, sizeof(buf));
        if (kernel_proc_copyout(sui, mb + SMD_SIG_VA, buf, SMD_SIG_LEN) == 0 &&
            memcmp(buf, SMD_SIG, SMD_SIG_LEN) == 0)
            smd_mb = mb;
    }
    if (!smd_mb) {
        puts("  dismiss: SystemModalDialog not found");
        return -1;
    }
    printf("  dismiss: SMD at 0x%lx\n", (unsigned long)smd_mb);

    /* Find the trampoline table in rodata */
    uint64_t tramp = find_trampoline_table(sui, smd_mb, 0x180000, 0x1D0000);
    if (!tramp) {
        puts("  dismiss: trampoline table not found");
        return -2;
    }

    /* Resolve RequestToClose (MethodDef index 68). */
    intptr_t fn = resolve_trampoline(sui, smd_mb, tramp, SMD_CLOSE_IDX);
    if (!fn) {
        puts("  dismiss: could not resolve RequestToClose");
        return -3;
    }
    printf("  dismiss: RequestToClose at 0x%lx\n", (unsigned long)fn);

    /* pt_call RequestToClose with a very short hold — just enough to
       fire the close event, then detach.  The event processes async. */
    intptr_t base = kernel_dynlib_mapbase_addr(sui, 0);
    intptr_t trap = find_cc_pad(sui, (uintptr_t)base);
    if (!trap) return -4;

    if (priv_ptrace(PT_ATTACH, sui, 0, 0) == -1) return -5;
    if (waitpid(sui, NULL, 0) == -1) {
        priv_ptrace(PT_DETACH, sui, 0, 0);
        return -6;
    }

    struct reg bak;
    if (priv_ptrace(PT_GETREGS, sui, (caddr_t)&bak, 0)) {
        priv_ptrace(PT_DETACH, sui, 0, 0);
        return -7;
    }

    struct reg jmp = bak;
    uint64_t retaddr = (uint64_t)trap;
    jmp.r_rsp -= 2048;
    jmp.r_rsp &= ~0xFULL;
    jmp.r_rsp -= 8;
    struct ptrace_io_desc iod = {
        .piod_op = PIOD_WRITE_D, .piod_offs = (void *)jmp.r_rsp,
        .piod_addr = &retaddr, .piod_len = 8
    };
    priv_ptrace(PT_IO, sui, (caddr_t)&iod, 0);
    jmp.r_rip = fn;
    jmp.r_rdi = 0; jmp.r_rsi = 0; jmp.r_rdx = 0; jmp.r_rcx = 0;
    priv_ptrace(PT_SETREGS, sui, (caddr_t)&jmp, 0);

    int status = 0;
    for (int t = 0; t < 100; t++) {
        if (priv_ptrace(PT_CONTINUE, sui, (caddr_t)1, 0) == -1) break;
        if (waitpid(sui, &status, 0) < 0) break;
        if (!WIFSTOPPED(status)) break;
        struct reg ret;
        priv_ptrace(PT_GETREGS, sui, (caddr_t)&ret, 0);
        if (WSTOPSIG(status) == SIGTRAP &&
            ((uint64_t)ret.r_rip == (uint64_t)trap ||
             (uint64_t)ret.r_rip == (uint64_t)trap + 1)) {
            printf("  dismiss: RequestToClose() = 0x%lx\n", (long)ret.r_rax);
            break;
        }
    }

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
    uint64_t gate1   = fw->gate1;
    int err = 0;
    err |= set_byte(sc_pid, (uintptr_t)mb + gate1,       "skip gate 1 (shutdownDdd)");
    err |= set_byte(sc_pid, (uintptr_t)mb + gate1 + 7,   "skip gate 2 (pairing cancel)");
    err |= set_byte(sc_pid, (uintptr_t)mb + gate1 + 1,   "EMU flag (pairing emulation)");
    err |= set_byte(sc_pid, (uintptr_t)mb + gate1 + 0xC, "EMU status check override");

    if (err) {
        puts("\nFAILED: one or more writes did not succeed");
        return 1;
    }
    puts("\nbypass flags written OK");

    /* ---- auto-dismiss dialog via SceShellUI ---- */
    pid_t sui_pid = -1;
    if (find_proc_pid("SceShellUI", &sui_pid) == 0) {
        puts("\ndismissing dialog...");
        dismiss_dialog(sui_pid);
    }

    puts("\nSUCCESS: DDD bypass active");
    notify("DDD bypass: active");
    return 0;
}
