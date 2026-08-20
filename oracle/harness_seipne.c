/* Capture exact (group, input-code, value) calls to original seipne_. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*seipne_t)(int *, int *, float *);
static seipne_t trampoline;
static FILE *log_file;

static void hooked(int *group, int *code, float *value)
{
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    if (group && code && value && *group >= 11 && *group <= 18) {
        uint32_t bits;
        memcpy(&bits, value, 4);
        fprintf(log_file, "group=%d code=%d bits=%08x\n", *group, *code, bits);
        fflush(log_file);
    }
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    trampoline(group, code, value);
}

static seipne_t install(void *real)
{
    const int copied = 9;
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    posix_memalign((void **)&tr, (size_t)page, (size_t)page);
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, copied);
    tr[copied] = 0x68;
    {
        uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;
    {
        uintptr_t first = (uintptr_t)real & ~(uintptr_t)(page - 1);
        mprotect((void *)first, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
        uint8_t patch[16] = {0x68, 0, 0, 0, 0, 0xc3};
        uint32_t destination = (uint32_t)(uintptr_t)&hooked;
        memcpy(patch + 1, &destination, 4);
        for (int i = 6; i < copied; ++i)
            patch[i] = 0x90;
        memcpy(real, patch, (size_t)copied);
    }
    return (seipne_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("seipne.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle)
        return 1;
    trampoline = install(dlsym(handle, "seipne_"));
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    return 0;
}
