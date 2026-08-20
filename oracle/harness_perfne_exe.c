/* Correlate each perfne_ result with its nested exe1ne_ evaluations. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*perfne_t)(void *, void *, void *, void *, void *, void *, void *);
typedef void (*exe1ne_t)(void *, void *, void *, void *, void *);
static perfne_t real_perfne;
static exe1ne_t real_exe1ne;
static FILE *log_file;
static int perf_call;
static int current_call = -1;

static uint32_t word(void *p)
{
    uint32_t value = 0;
    if (p)
        memcpy(&value, p, 4);
    return value;
}

static void hooked_exe(void *a1, void *a2, void *a3, void *a4, void *a5)
{
    real_exe1ne(a1, a2, a3, a4, a5);
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file, "E perf=%d w=%08x,%08x,%08x out=%08x\n",
            current_call, word(a2), word((uint8_t *)a2 + 4),
            word((uint8_t *)a2 + 8), word(a5));
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
}

static void hooked_perf(void *a1, void *a2, void *a3, void *a4,
                        void *a5, void *a6, void *a7)
{
    const int previous = current_call;
    const int call = perf_call++;
    current_call = call;
    real_perfne(a1, a2, a3, a4, a5, a6, a7);
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file,
            "P perf=%d group=%d weight=%08x v1vr=%08x v2vs=%08x out=%08x\n",
            call, a1 ? *(int *)a1 : -1, word(a2), word(a3), word(a4), word(a7));
    fflush(log_file);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    current_call = previous;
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
        mprotect((void *)first, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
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
    log_file = fopen("perfne_exe.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!log_file || !handle)
        return 1;
    real_exe1ne = (exe1ne_t)install(dlsym(handle, "exe1ne_"),
                                    (void *)&hooked_exe, 6);
    real_perfne = (perfne_t)install(dlsym(handle, "perfne_"),
                                   (void *)&hooked_perf, 9);
    if (!real_exe1ne || !real_perfne)
        return 1;
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d correlated perfne calls\n", perf_call);
    return 0;
}
