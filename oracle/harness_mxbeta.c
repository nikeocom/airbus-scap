/* Capture the mxbeta_ brake-weight candidate combiner. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef float (*mxbeta_t)(void *);
static mxbeta_t trampoline;
static FILE *log_file;
static int call_count;
static uintptr_t library_base;

static float hooked(void *weight)
{
    uint32_t weightBits = 0;
    if (weight)
        memcpy(&weightBits, weight, 4);
    const float result = trampoline(weight);
    uint8_t fpu[108];
    uint32_t bits;
    memcpy(&bits, &result, 4);
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file, "call=%d weight=%08x result=%08x\n",
            call_count++, weightBits, bits);
    fprintf(log_file, " globals=");
    for (int offset = -0x12d0; offset <= -0x1200; offset += 4) {
        uint32_t value;
        memcpy(&value, (void *)(library_base + 0x6dc120 + offset), 4);
        fprintf(log_file, "%s%d:%08x", offset == -0x12d0 ? "" : ",", offset, value);
    }
    for (int offset = 0x3378; offset <= 0x3408; offset += 0x90) {
        void *state = NULL;
        memcpy(&state, (void *)(library_base + 0x6dc120 + offset), 4);
        fprintf(log_file, " ptr%d=", offset);
        if (state)
            for (int i = 0; i < 8; ++i) {
                uint32_t value;
                memcpy(&value, (uint8_t *)state + i * 4, 4);
                fprintf(log_file, "%s%08x", i ? "," : "", value);
            }
    }
    fprintf(log_file, "\n");
    fflush(log_file);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    return result;
}

static mxbeta_t install(void *real)
{
    const int copied = 7; /* sub esp,0xc; mov eax,[esp+0x10] */
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    if (posix_memalign((void **)&tr, (size_t)page, (size_t)page) != 0)
        return NULL;
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, copied);
    tr[copied] = 0x68;
    {
        const uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;
    {
        const uintptr_t first = (uintptr_t)real & ~(uintptr_t)(page - 1);
        mprotect((void *)first, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
        uint8_t patch[7] = {0x68, 0, 0, 0, 0, 0xc3, 0x90};
        const uint32_t destination = (uint32_t)(uintptr_t)&hooked;
        memcpy(patch + 1, &destination, 4);
        memcpy(real, patch, sizeof(patch));
    }
    return (mxbeta_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("mxbeta.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!log_file || !handle)
        return 1;
    library_base = (uintptr_t)((struct link_map *)handle)->l_addr;
    trampoline = install(dlsym(handle, "mxbeta_"));
    if (!trampoline)
        return 1;
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d mxbeta calls\n", call_count);
    return 0;
}
