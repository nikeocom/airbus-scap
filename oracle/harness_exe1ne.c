/* Dump the five exe1ne_ argument arrays before/after selected calls. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*exe1ne_t)(void *, void *, void *, void *, void *);
static exe1ne_t trampoline;
static FILE *log_file;
static int call_count;

static void dump_call(void **args)
{
    uint32_t *weights = (uint32_t *)args[1];
    int *descriptor = (int *)args[2];
    uint32_t *inputs = (uint32_t *)args[3];
    uint32_t *outputs = (uint32_t *)args[4];
    const int input_count = descriptor ? descriptor[2] : 0;
    fprintf(log_file,
            "call=%d w=%08x,%08x,%08x topo=%d,%d,%d,%d in=",
            call_count, weights[0], weights[1], weights[2],
            descriptor[2], descriptor[3], descriptor[4], descriptor[5]);
    for (int i = 0; i < input_count && i < 16; ++i) {
        fprintf(log_file, "%s%08x", i ? "," : "", inputs[i]);
    }
    fprintf(log_file, " out=%08x\n", outputs[0]);
    fflush(log_file);
}

static void hooked(void *a1, void *a2, void *a3, void *a4, void *a5)
{
    void *args[5] = {a1, a2, a3, a4, a5};
    uint8_t fpu[108];
    trampoline(a1, a2, a3, a4, a5);
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    dump_call(args);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    ++call_count;
}

static exe1ne_t install(void *real)
{
    const int copied = 6;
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
        uint8_t patch[6] = {0x68, 0, 0, 0, 0, 0xc3};
        uint32_t destination = (uint32_t)(uintptr_t)&hooked;
        memcpy(patch + 1, &destination, 4);
        memcpy(real, patch, sizeof(patch));
    }
    return (exe1ne_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("exe1ne.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle)
        return 1;
    trampoline = install(dlsym(handle, "exe1ne_"));
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d exe1ne calls\n", call_count);
    return 0;
}
