/* Correlate ftd1mo_ scalar evaluations with their nested perfne_ group. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef float (*ftd1mo_t)(void *);
typedef void (*perfne_t)(void *, void *, void *, void *, void *, void *, void *);
static ftd1mo_t real_ftd1mo;
static perfne_t real_perfne;
static FILE *log_file;
static int depth;
static int call_count;

static uint32_t word(void *p)
{
    uint32_t value = 0;
    if (p)
        memcpy(&value, p, 4);
    return value;
}

static void hooked_perfne(void *a1, void *a2, void *a3, void *a4,
                          void *a5, void *a6, void *a7)
{
    real_perfne(a1, a2, a3, a4, a5, a6, a7);
    if (depth <= 0)
        return;
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file,
            " nested group=%d weight=%08x v1vr=%08x v2vs=%08x out=%08x\n",
            a1 ? *(int *)a1 : -1, word(a2), word(a3), word(a4), word(a7));
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
}

static float hooked_ftd1mo(void *x)
{
    ++depth;
    const float result = real_ftd1mo(x);
    --depth;
    uint8_t fpu[108];
    uint32_t result_bits;
    memcpy(&result_bits, &result, 4);
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file, "ftd call=%d x=%08x result=%08x\n",
            call_count++, word(x), result_bits);
    fflush(log_file);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    return result;
}

static void *install(void *real, void *wrapper, int copied)
{
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    if (posix_memalign((void **)&tr, (size_t)page, (size_t)page) != 0)
        return NULL;
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, (size_t)copied);
    tr[copied] = 0x68;
    {
        const uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;
    {
        const uintptr_t first = (uintptr_t)real & ~(uintptr_t)(page - 1);
        mprotect((void *)first, (size_t)page,
                 PROT_READ | PROT_WRITE | PROT_EXEC);
        uint8_t patch[16] = {0x68, 0, 0, 0, 0, 0xc3};
        const uint32_t destination = (uint32_t)(uintptr_t)wrapper;
        memcpy(patch + 1, &destination, 4);
        for (int i = 6; i < copied; ++i)
            patch[i] = 0x90;
        memcpy(real, patch, (size_t)copied);
    }
    return tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("ftd_perfne.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!log_file || !handle)
        return 1;
    real_ftd1mo = (ftd1mo_t)install(
        dlsym(handle, "ftd1mo_"), (void *)&hooked_ftd1mo, 6);
    real_perfne = (perfne_t)install(
        dlsym(handle, "perfne_"), (void *)&hooked_perfne, 9);
    if (!real_ftd1mo || !real_perfne)
        return 1;
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d ftd1mo calls\n", call_count);
    return 0;
}
