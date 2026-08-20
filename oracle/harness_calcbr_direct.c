/* Probe the BRAKE module solver with deterministic scalar callbacks. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float linear(float *x) { return *x; }
static float decreasing(float *x) { return 10.0f - *x; }
static float quadratic(float *x) { return *x * *x; }

typedef void (*setter1_t)(void *);
typedef void (*setter2_t)(void *, void *);
typedef void (*setter4_t)(void *, void *, void *, void *);
typedef void (*calc_t)(void *);

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    void *handle = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }

    setter1_t setmbr = (setter1_t)dlsym(handle, "setmbr_");
    setter2_t setpbr = (setter2_t)dlsym(handle, "setpbr_");
    setter4_t setibr = (setter4_t)dlsym(handle, "setibr_");
    setter1_t setybr = (setter1_t)dlsym(handle, "setybr_");
    calc_t calcbr = (calc_t)dlsym(handle, "calcbr_");
    setter1_t getabr = (setter1_t)dlsym(handle, "getabr_");

    for (int mode = 1; mode <= 4; ++mode) {
        const struct {
            const char *name;
            float (*callback)(float *);
            float target;
        } cases[] = {
            {"linear", linear, 3.25f},
            {"decreasing", decreasing, 3.25f},
            {"quadratic", quadratic, 20.25f},
        };
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            float lower = 0.0f, upper = 10.0f;
            float iterations = 100.0f, tolerance = 1.0e-5f;
            float parameter1 = 1.0f, parameter2 = 1.0f;
            float result = NAN;
            setmbr(&mode);
            setpbr(&parameter1, &parameter2);
            setibr(&lower, &upper, &iterations, &tolerance);
            setybr((void *)&cases[i].target);
            calcbr((void *)cases[i].callback);
            getabr(&result);
            printf("mode=%d case=%s result=%.9g\n",
                   mode, cases[i].name, result);
        }
    }
    return 0;
}
