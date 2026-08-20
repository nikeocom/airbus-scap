/* Capture per-layer activation codes passed to the original calcne_.
 *
 * calcne_(mode, weights, activation, input, output, weight_pos, layer)
 * applies activation only when *mode == 2:
 *   1 = sigeto_ (logistic), 2 = sigtto_ (atan), 3 = sigrto_ (softsign).
 *
 * Build and run in the same 32-bit environment as harness.c.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*calcne_t)(void *, void *, void *, void *, void *, void *, void *);

static calcne_t trampoline;
static FILE *log_file;
static int call_count;

static void hooked_calcne(void *mode, void *weights, void *activation,
                          void *input, void *output, void *weight_pos,
                          void *layer)
{
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    if (call_count < 256) {
        int m = mode ? *(int *)mode : -1;
        int a = activation ? *(int *)activation : -1;
        int l = layer ? *(int *)layer : -1;
        fprintf(log_file, "calcne call=%d mode=%d activation=%d layer=%d\n",
                call_count, m, a, l);
        fflush(log_file);
    }
    ++call_count;
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    trampoline(mode, weights, activation, input, output, weight_pos, layer);
}

static void make_writable(void *address, size_t size)
{
    const long page = sysconf(_SC_PAGESIZE);
    const uintptr_t first = (uintptr_t)address & ~(uintptr_t)(page - 1);
    const uintptr_t end = ((uintptr_t)address + size + page - 1) & ~(uintptr_t)(page - 1);
    mprotect((void *)first, end - first, PROT_READ | PROT_WRITE | PROT_EXEC);
}

static calcne_t install_detour(void *real, void *wrapper)
{
    const int copied = 6; /* push edi; push esi; push ebp; sub esp,0x2c */
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    if (posix_memalign((void **)&tr, (size_t)page, (size_t)page) != 0)
        return NULL;
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, copied);
    tr[copied] = 0x68; /* push real+copied; ret */
    {
        uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;

    make_writable(real, copied);
    {
        uint8_t patch[6] = {0x68, 0, 0, 0, 0, 0xc3};
        uint32_t destination = (uint32_t)(uintptr_t)wrapper;
        memcpy(patch + 1, &destination, 4);
        memcpy(real, patch, sizeof(patch));
    }
    return (calcne_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <lib.so> <case.IN>\n", argv[0]);
        return 2;
    }
    log_file = fopen("calcne.log", "w");
    if (!log_file)
        return 1;
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    void *real = dlsym(handle, "calcne_");
    if (!real)
        return 1;
    trampoline = install_detour(real, (void *)&hooked_calcne);
    if (!trampoline)
        return 1;

    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d calcne calls\n", call_count);
    return 0;
}
