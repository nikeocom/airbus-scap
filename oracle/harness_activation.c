/* Count activation-function calls made by the original neuron evaluator. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef float (*activation_t)(float *);

static activation_t real_logistic;
static activation_t real_atan;
static activation_t real_softsign;
static unsigned long count_logistic;
static unsigned long count_atan;
static unsigned long count_softsign;

static float hook_logistic(float *x) { ++count_logistic; return real_logistic(x); }
static float hook_atan(float *x) { ++count_atan; return real_atan(x); }
static float hook_softsign(float *x) { ++count_softsign; return real_softsign(x); }

static void make_writable(void *address, size_t size)
{
    const long page = sysconf(_SC_PAGESIZE);
    const uintptr_t first = (uintptr_t)address & ~(uintptr_t)(page - 1);
    const uintptr_t end = ((uintptr_t)address + size + page - 1) & ~(uintptr_t)(page - 1);
    mprotect((void *)first, end - first, PROT_READ | PROT_WRITE | PROT_EXEC);
}

static activation_t install_detour(void *real, void *wrapper, int copied)
{
    const long page = sysconf(_SC_PAGESIZE);
    uint8_t *tr = NULL;
    if (posix_memalign((void **)&tr, (size_t)page, (size_t)page) != 0)
        return NULL;
    mprotect(tr, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(tr, real, (size_t)copied);
    tr[copied] = 0x68;
    {
        uint32_t continuation = (uint32_t)((uintptr_t)real + copied);
        memcpy(tr + copied + 1, &continuation, 4);
    }
    tr[copied + 5] = 0xc3;
    make_writable(real, (size_t)copied);
    {
        uint8_t patch[16] = {0x68, 0, 0, 0, 0, 0xc3};
        uint32_t destination = (uint32_t)(uintptr_t)wrapper;
        memcpy(patch + 1, &destination, 4);
        for (int i = 6; i < copied; ++i)
            patch[i] = 0x90;
        memcpy(real, patch, (size_t)copied);
    }
    return (activation_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <lib.so> <case.IN>\n", argv[0]);
        return 2;
    }
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    real_logistic = install_detour(dlsym(handle, "sigeto_"), (void *)&hook_logistic, 7);
    real_atan = install_detour(dlsym(handle, "sigtto_"), (void *)&hook_atan, 8);
    real_softsign = install_detour(dlsym(handle, "sigrto_"), (void *)&hook_softsign, 8);
    if (!real_logistic || !real_atan || !real_softsign)
        return 1;

    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    printf("logistic=%lu atan=%lu softsign=%lu\n",
           count_logistic, count_atan, count_softsign);
    return 0;
}
