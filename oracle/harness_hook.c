/* End-to-end SCAP harness that intercepts the take-off performance routines
 * with INLINE DETOURS (the library is -Bsymbolic, so intra-DSO calls are bound
 * directly and cannot be caught by GOT patching). For each target we:
 *   1. copy the first COPYLEN prologue bytes into an RWX trampoline,
 *   2. append "jmp real+COPYLEN" to the trampoline (so the trampoline behaves
 *      exactly like the original routine),
 *   3. overwrite the real entry with "jmp my_wrapper" (5 bytes) + nop padding.
 * my_wrapper logs the pointer arguments (as float) before and after calling the
 * trampoline, so both inputs and the values written back to out-args are seen.
 *
 * Build (32-bit): gcc -O0 -o harness_hook32 harness_hook.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define NARG 14
typedef void (*subr_t)(void *, void *, void *, void *, void *, void *, void *,
                       void *, void *, void *, void *, void *, void *, void *);

static FILE     *g_log  = NULL;
static int       g_call = 0;
static uintptr_t g_base = 0;   /* library load bias */

/* Safe memory read: returns 1 if [addr,addr+n) is readable, else 0. */
static sigjmp_buf g_jb;
static volatile int g_faulting = 0;
static void segv_handler(int sig) { (void)sig; if (g_faulting) siglongjmp(g_jb, 1); }
static int safe_read(const void *addr, void *dst, size_t n)
{
    g_faulting = 1;
    if (sigsetjmp(g_jb, 1)) { g_faulting = 0; return 0; }
    memcpy(dst, addr, n);
    g_faulting = 0;
    return 1;
}

/* Dump a window of dwords at addr, showing float + int, flagging plausible
 * take-off weights (60..95 t). Follows nothing; caller controls levels. */
static void dump_window(const char *tag, const void *addr, int ndw)
{
    fprintf(g_log, "    %s @%p:", tag, addr);
    for (int i = 0; i < ndw; i++) {
        uint32_t w;
        if (!safe_read((const uint8_t *)addr + i * 4, &w, 4)) { fprintf(g_log, " [unreadable]"); break; }
        float f; memcpy(&f, &w, 4);
        char mark = (f > 60000.0f && f < 95000.0f) ? '*' : ' ';
        fprintf(g_log, " [%d]%c%.4g", i, mark, (double)f);
    }
    fprintf(g_log, "\n");
    fflush(g_log);
}

/* Log raw 4-byte words as hex only -- NO floating point formatting. perfne_ is
 * called deep inside x87-heavy code; using the FPU here (e.g. printf %g) can
 * overflow the x87 stack and corrupt/crash the host computation. We also save
 * and restore the full x87 state around the wrapper body for safety. */
static void dump_args(const char *name, void **a, const char *when, int id)
{
    fprintf(g_log, "#%d %s %s", id, name, when);
    for (int i = 0; i < NARG; i++) {
        void *p = a[i];
        if (!p) { fprintf(g_log, " a%d=NULL", i + 1); continue; }
        uint32_t w; memcpy(&w, p, 4);
        fprintf(g_log, " a%d=%08x", i + 1, w);
    }
    fprintf(g_log, "\n");

    if (strcmp(name, "wlimta_") == 0) {
        /* Global weight-iteration struct: pointer at GOT(0x6dc120)+0x3144. */
        void *sp = NULL;
        if (safe_read((void *)(g_base + 0x6df264), &sp, 4) && sp) {
            dump_window("wstruct+0x1f0", (uint8_t *)sp + 0x1f0, 32);
            dump_window("wstruct+0x270", (uint8_t *)sp + 0x270, 32);
        }
        /* Each arg pointer -> a window of floats (level 0) and one deref down. */
        for (int i = 0; i < NARG; i++) {
            if (!a[i]) continue;
            char t[16]; snprintf(t, sizeof t, "a%d", i + 1);
            dump_window(t, a[i], 8);
        }
    }
    fflush(g_log);
}

#define LOGCAP 12
#define DEFHOOK(NAME)                                                        \
static subr_t tramp_##NAME = NULL;                                           \
static int    cnt_##NAME = 0;                                                \
static void my_##NAME(void *a1, void *a2, void *a3, void *a4, void *a5,      \
                      void *a6, void *a7, void *a8, void *a9, void *a10,     \
                      void *a11, void *a12, void *a13, void *a14)            \
{                                                                            \
    void *a[NARG] = {a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14};        \
    int log = (cnt_##NAME++ < LOGCAP);                                       \
    if (log) {                                                               \
        uint8_t fpu[108];                                                    \
        __asm__ __volatile__("fnsave %0" : "=m"(fpu));                       \
        int id = g_call++;                                                   \
        dump_args(#NAME, a, "IN ", id);                                      \
        __asm__ __volatile__("frstor %0" : : "m"(fpu));                      \
        tramp_##NAME(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14);        \
        __asm__ __volatile__("fnsave %0" : "=m"(fpu));                       \
        dump_args(#NAME, a, "OUT", id);                                      \
        __asm__ __volatile__("frstor %0" : : "m"(fpu));                      \
    } else {                                                                 \
        tramp_##NAME(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14);        \
    }                                                                        \
}

DEFHOOK(cfldpe_)
DEFHOOK(cfsgpe_)
DEFHOOK(cssgpe_)
DEFHOOK(casdpe_)
DEFHOOK(cabflf_)
DEFHOOK(gfldlf_)
DEFHOOK(wlimta_)
DEFHOOK(cvspe_)
DEFHOOK(gdvrpe_)
DEFHOOK(sdvrpe_)
DEFHOOK(perfne_)
DEFHOOK(perlne_)
DEFHOOK(wdvmta_)
DEFHOOK(wpalta_)
DEFHOOK(chkwli_)
DEFHOOK(cpv1ta_)
DEFHOOK(procta_)
DEFHOOK(sfsgta_)

static uint8_t *g_tramp = NULL;
static size_t   g_toff  = 0;

static void unprotect(void *addr, size_t n)
{
    long pg = sysconf(_SC_PAGESIZE);
    uintptr_t a = (uintptr_t)addr & ~(pg - 1);
    uintptr_t end = (uintptr_t)addr + n;
    size_t len = ((end + pg - 1) & ~(pg - 1)) - a;
    mprotect((void *)a, len, PROT_READ | PROT_WRITE | PROT_EXEC);
}

/* Install an inline detour on real -> wrapper, returning a callable trampoline
 * that runs the original routine. copylen bytes of the prologue are relocated
 * (must be a whole-instruction boundary >= 5). */
static subr_t detour(void *real, void *wrapper, int copylen)
{
    uint8_t *t = g_tramp + g_toff;
    g_toff += copylen + 6;
    memcpy(t, real, copylen);
    /* Absolute continue -> real+copylen (trampoline is far from the library). */
    t[copylen] = 0x68; /* push imm32 */
    uint32_t cont = (uint32_t)((uintptr_t)real + copylen);
    memcpy(t + copylen + 1, &cont, 4);
    t[copylen + 5] = 0xC3; /* ret */

    unprotect(real, copylen);
    uint8_t patch[16];
    /* Absolute transfer (wrapper may be >2GB away): push imm32; ret. */
    patch[0] = 0x68; /* push imm32 */
    uint32_t wabs = (uint32_t)(uintptr_t)wrapper;
    memcpy(patch + 1, &wabs, 4);
    patch[5] = 0xC3; /* ret */
    for (int i = 6; i < copylen; i++) patch[i] = 0x90; /* nop pad */
    memcpy(real, patch, copylen);
    return (subr_t)t;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s <lib.so> <case.IN>\n", argv[0]); return 2; }
    const char *lp = getenv("NEURON_LOG");
    g_log = fopen(lp ? lp : "neuron.log", "w");
    if (!g_log) g_log = stderr;

    signal(SIGSEGV, segv_handler);

    void *h = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    g_base = (uintptr_t)((struct link_map *)h)->l_addr;

    /* Trampoline buffer inside the harness heap (a fixed-hint mmap can steal a
     * region the library runtime needs, corrupting the computation). All detour
     * jumps are absolute, so its distance from the library does not matter. */
    long pg = sysconf(_SC_PAGESIZE);
    void *tr = NULL;
    if (posix_memalign(&tr, pg, 65536) != 0) { perror("posix_memalign"); return 1; }
    mprotect(tr, 65536, PROT_READ | PROT_WRITE | PROT_EXEC);
    g_tramp = (uint8_t *)tr;
    fprintf(stderr, "tramp region=%p cvspe=%p\n", (void *)g_tramp, dlsym(h, "cvspe_"));

    int nohook = getenv("NOHOOK") != NULL;
#define INSTALL(NAME, LEN)                                                   \
    do { if (nohook) break; void *r = dlsym(h, #NAME);                       \
         tramp_##NAME = detour(r, (void *)&my_##NAME, LEN);                  \
         fprintf(stderr, "detour %-9s real=%p tramp=%p\n", #NAME, r,         \
                 (void *)tramp_##NAME); } while (0)

    INSTALL(wlimta_, 6);
    INSTALL(wdvmta_, 9);
    INSTALL(wpalta_, 7);
    INSTALL(sfsgta_, 8);

    if (getenv("SELFTEST")) {
        static float dummy[64]; static int grp = 11; void *d[NARG];
        d[0] = &grp; for (int i = 1; i < NARG; i++) d[i] = &dummy[i];
        fprintf(stderr, "self-test perfne entry ...\n");
        ((subr_t)dlsym(h, "perfne_"))(d[0],d[1],d[2],d[3],d[4],d[5],d[6],
                                      d[7],d[8],d[9],d[10],d[11],d[12],d[13]);
        fprintf(stderr, "self-test returned\n");
    }

    void (*runscap)(const char *, int) = (void (*)(const char *, int))dlsym(h, "runscap_");
    if (!runscap) { fprintf(stderr, "dlsym runscap_: %s\n", dlerror()); return 1; }
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "runscap done, %d hook calls\n", g_call);
    return 0;
}
