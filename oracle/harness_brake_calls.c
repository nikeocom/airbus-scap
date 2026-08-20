/* Trace the public BRAKE module API used by cbelta_. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef void (*subr_t)(void *, void *, void *, void *);
static FILE *log_file;
static int sequence;

#define DECLARE(NAME) static subr_t real_##NAME
DECLARE(setibr_);
DECLARE(setpbr_);
DECLARE(setybr_);
DECLARE(setmbr_);
DECLARE(setobr_);
DECLARE(calcbr_);
DECLARE(getabr_);

static uint32_t word(void *p)
{
    uint32_t value = 0;
    if (p)
        memcpy(&value, p, 4);
    return value;
}

static void log_call(const char *phase, const char *name,
                     void *a1, void *a2, void *a3, void *a4)
{
    fprintf(log_file, "%04d %s %s %08x %08x %08x %08x\n",
            sequence, phase, name, word(a1), word(a2), word(a3), word(a4));
    fflush(log_file);
}

#define WRAPPER(NAME)                                                        \
static void hook_##NAME(void *a1, void *a2, void *a3, void *a4)             \
{                                                                            \
    uint8_t fpu[108];                                                         \
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));                           \
    log_call("IN ", #NAME, a1, a2, a3, a4);                                 \
    __asm__ __volatile__("frstor %0" : : "m"(fpu));                          \
    real_##NAME(a1, a2, a3, a4);                                             \
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));                           \
    log_call("OUT", #NAME, a1, a2, a3, a4);                                 \
    ++sequence;                                                               \
    __asm__ __volatile__("frstor %0" : : "m"(fpu));                          \
}

WRAPPER(setibr_)
WRAPPER(setpbr_)
WRAPPER(setybr_)
WRAPPER(setmbr_)
WRAPPER(setobr_)
WRAPPER(getabr_)

static void hook_calcbr_(void *a1, void *a2, void *a3, void *a4)
{
    uint8_t fpu[108];
    Dl_info info;
    const char *callback = "?";
    if (dladdr(a1, &info) && info.dli_sname)
        callback = info.dli_sname;
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    fprintf(log_file, "%04d IN  calcbr_ callback=%s@%p\n",
            sequence, callback, a1);
    fflush(log_file);
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
    real_calcbr_(a1, a2, a3, a4);
    float result = 0.0f;
    __asm__ __volatile__("fnsave %0" : "=m"(fpu));
    ((void (*)(float *))dlsym(RTLD_NEXT, "getabr_"))(&result);
    uint32_t resultBits;
    memcpy(&resultBits, &result, 4);
    fprintf(log_file, "%04d OUT calcbr_ callback=%s result=%08x\n",
            sequence, callback, resultBits);
    fflush(log_file);
    ++sequence;
    __asm__ __volatile__("frstor %0" : : "m"(fpu));
}

static subr_t install(void *real, void *wrapper, int copied)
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
    return (subr_t)tr;
}

int main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    log_file = fopen("brake_calls.log", "w");
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!log_file || !handle)
        return 1;
#define INSTALL(NAME)                                                        \
    do {                                                                     \
        if (strcmp(argv[3], #NAME) == 0) {                                   \
            real_##NAME = install(dlsym(handle, #NAME),                      \
                                  (void *)&hook_##NAME, 6);                   \
            if (!real_##NAME) return 1;                                      \
        }                                                                    \
    } while (0)
    INSTALL(setibr_);
    INSTALL(setpbr_);
    INSTALL(setybr_);
    INSTALL(setmbr_);
    INSTALL(setobr_);
    INSTALL(calcbr_);
    INSTALL(getabr_);
#undef INSTALL
    void (*runscap)(const char *, int) =
        (void (*)(const char *, int))dlsym(handle, "runscap_");
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "captured %d brake API calls\n", sequence);
    return 0;
}
