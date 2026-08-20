/* Capture cbelta_ arguments and brake-limit common-block state. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*cbelta_t)(void *, void *);
static cbelta_t trampoline;
static FILE *log_file;
static uintptr_t library_base;
static int call_count;

static void dump(const char *phase, void *a1, void *a2)
{
    void *state = NULL;
    memcpy(&state, (void *)(library_base + 0x6df264), 4);
    uint32_t arg1 = 0, arg2 = 0;
    if (a1) memcpy(&arg1, a1, 4);
    if (a2) memcpy(&arg2, a2, 4);
    fprintf(log_file, "%s call=%d a1=%08x a2=%08x state=", phase, call_count, arg1, arg2);
    if (state) {
        for (int offset = 0x140; offset <= 0x19c; offset += 4) {
            uint32_t value;
            memcpy(&value, (uint8_t *)state + offset, 4);
            fprintf(log_file, "%s%03x:%08x", offset == 0x140 ? "" : ",", offset, value);
        }
    }
    fprintf(log_file, "\n");
    fflush(log_file);
}

static void hooked(void *a1, void *a2)
{
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    dump("IN ", a1, a2);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    trampoline(a1, a2);
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    dump("OUT", a1, a2);
    ++call_count;
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
}

static cbelta_t install(void *real)
{
    const int copied = 6;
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
        uint8_t patch[6] = {0x68, 0, 0, 0, 0, 0xc3};
        const uint32_t destination = (uint32_t)(uintptr_t)&hooked;
        memcpy(patch + 1, &destination, 4);
        memcpy(real, patch, sizeof(patch));
    }
    return (cbelta_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("cbelta.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!log_file || !handle)
        return 1;
    library_base = (uintptr_t)((struct link_map *)handle)->l_addr;
    trampoline = install(dlsym(handle, "cbelta_"));
    if (!trampoline)
        return 1;
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d cbelta calls\n", call_count);
    return 0;
}
