/* Probe perfne_'s categorical region selector for every bleed/config tuple. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*exe1ne_t)(void *, void *, void *, void *, void *);
typedef void (*perfne_t)(int *, float *, float *, float *,
                         float *, float *, float *);
typedef void (*seipne_t)(int *, int *, float *);
static exe1ne_t real_exe1ne;
static int current_config, current_anti_ice, current_packs;

static uint32_t word(void *p)
{
    uint32_t value;
    memcpy(&value, p, 4);
    return value;
}

static void hooked_exe(void *a1, void *a2, void *a3, void *a4, void *a5)
{
    real_exe1ne(a1, a2, a3, a4, a5);
    uint8_t fpu[108];
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    printf(" config=%d anti=%d packs=%d net=%08x,%08x,%08x out=%08x\n",
           current_config, current_anti_ice, current_packs,
           word(a2), word((uint8_t *)a2 + 4), word((uint8_t *)a2 + 8), word(a5));
    fflush(stdout);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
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
    if (argc != 3) {
        fprintf(stderr, "usage: %s <lib.so> <bank.pre>\n", argv[0]);
        return 2;
    }
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle)
        return 1;
    void (*sefnne)(const char *, int) = dlsym(handle, "sefnne_");
    void (*loadne)(void) = dlsym(handle, "loadne_");
    seipne_t seipne = (seipne_t)dlsym(handle, "seipne_");
    perfne_t perfne = (perfne_t)dlsym(handle, "perfne_");
    real_exe1ne = (exe1ne_t)install(dlsym(handle, "exe1ne_"),
                                    (void *)&hooked_exe, 6);
    if (!sefnne || !loadne || !seipne || !perfne || !real_exe1ne)
        return 1;
    char path[128];
    memset(path, ' ', sizeof(path));
    memcpy(path, argv[2], strlen(argv[2]) < sizeof(path) ? strlen(argv[2]) : sizeof(path));
    sefnne(path, 128);
    loadne();

    int group = 17;
    const int fixedCodes[] = {3, 4, 5, 6};
    const float fixedValues[] = {-10.0f, 1500.0f, 0.0f, 0.0f};
    for (int i = 0; i < 4; ++i)
        seipne(&group, (int *)&fixedCodes[i], (float *)&fixedValues[i]);
    for (current_config = 2; current_config <= 4; ++current_config)
        for (current_anti_ice = 1; current_anti_ice <= 3; ++current_anti_ice)
            for (current_packs = 1; current_packs <= 2; ++current_packs) {
                int code;
                float value;
                code = 2; value = (float)current_config; seipne(&group, &code, &value);
                code = 14; value = (float)current_anti_ice; seipne(&group, &code, &value);
                code = 16; value = (float)current_packs; seipne(&group, &code, &value);
                float weight = 80000.0f, v1vr = 0.9f, v2vs = 1.16f;
                float c1 = 0.0f, c2 = 0.0f, out = 0.0f;
                perfne(&group, &weight, &v1vr, &v2vs, &c1, &c2, &out);
                printf(" result config=%d anti=%d packs=%d value=%.7g\n",
                       current_config, current_anti_ice, current_packs, out);
            }
    return 0;
}
