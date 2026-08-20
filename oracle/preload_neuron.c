/* LD_PRELOAD interposer for the OCTOPUS neuron module.
 *
 * Runs inside a full end-to-end runscap_ call (everything initialised), and
 * logs every group evaluation with its inputs. This gives the GROUND-TRUTH
 * mapping (group, input-vector) -> output that perfne_ actually computes, so
 * we can validate / fix the C++ evaluateGroup.
 *
 * Fortran/IA-32 signatures (reversed from scap_octopus_linux.so):
 *   seipne_(int *group, int *code, float *value)          -- set one input
 *   perfne_(int *group, void*, void*, void*,
 *           float *c1, float *c2, float *out)             -- evaluate group
 *
 * Output: NEURON_LOG (env, default ./neuron.log), one record per perfne_ call:
 *   G <group> IN <code>:<val> ... OUT <out>
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXIN 64
static int   g_codes[MAXIN];
static float g_vals[MAXIN];
static int   g_n = 0;
static int   g_group = -1;
static FILE *g_log = NULL;

static FILE *logf(void)
{
    if (!g_log) {
        const char *p = getenv("NEURON_LOG");
        g_log = fopen(p ? p : "neuron.log", "w");
        if (!g_log) g_log = stderr;
    }
    return g_log;
}

void seipne_(const int *group, const int *code, const float *value)
{
    static void (*real)(const int *, const int *, const float *) = NULL;
    if (!real) real = dlsym(RTLD_NEXT, "seipne_");

    if (*group != g_group) { g_group = *group; g_n = 0; }
    if (g_n < MAXIN) { g_codes[g_n] = *code; g_vals[g_n] = *value; g_n++; }

    real(group, code, value);
}

void perfne_(const int *group, void *a2, void *a3, void *a4,
             const float *c1, const float *c2, float *out)
{
    static void (*real)(const int *, void *, void *, void *,
                        const float *, const float *, float *) = NULL;
    if (!real) real = dlsym(RTLD_NEXT, "perfne_");

    real(group, a2, a3, a4, c1, c2, out);

    FILE *f = logf();
    fprintf(f, "G %d IN", *group);
    if (*group == g_group) {
        for (int i = 0; i < g_n; i++)
            fprintf(f, " %d:%.7g", g_codes[i], (double)g_vals[i]);
    }
    fprintf(f, " OUT %.7g\n", (double)*out);
    fflush(f);
}
