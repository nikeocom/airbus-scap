/* Capture perfne_ inputs/outputs without disturbing the original x87 state. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*perfne_t)(void *, void *, void *, void *, void *, void *, void *);
static perfne_t trampoline;
static FILE *log_file;
static int call_count;

static void hooked(void *a1, void *a2, void *a3, void *a4,
                   void *a5, void *a6, void *a7)
{
    trampoline(a1, a2, a3, a4, a5, a6, a7);
    uint8_t fpu[108];
    uint32_t words[6] = {0};
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    void *args[6] = {a2, a3, a4, a5, a6, a7};
    for (int i = 0; i < 6; ++i)
        if (args[i])
            memcpy(&words[i], args[i], 4);
    fprintf(log_file,
            "call=%d group=%d a2=%08x a3=%08x a4=%08x c1=%08x c2=%08x out=%08x\n",
            call_count++, a1 ? *(int *)a1 : -1,
            words[0], words[1], words[2], words[3], words[4], words[5]);
    fflush(log_file);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
}

static perfne_t install(void *real)
{
    const int copied = 9; /* push edi/esi/ebp; sub esp,0xae0 */
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    if (posix_memalign((void **)&tr, (size_t)page, (size_t)page) != 0)
        return NULL;
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, copied);
    tr[copied] = 0x68;
    {
        uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;
    {
        const uintptr_t first = (uintptr_t)real & ~(uintptr_t)(page - 1);
        mprotect((void *)first, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
        uint8_t patch[9] = {0x68, 0, 0, 0, 0, 0xc3, 0x90, 0x90, 0x90};
        const uint32_t destination = (uint32_t)(uintptr_t)&hooked;
        memcpy(patch + 1, &destination, 4);
        memcpy(real, patch, sizeof(patch));
    }
    return (perfne_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    log_file = fopen("perfne.log", "w");
    if (!log_file)
        return 1;
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle)
        return 1;
    trampoline = install(dlsym(handle, "perfne_"));
    if (!trampoline)
        return 1;
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d perfne calls\n", call_count);
    return 0;
}
