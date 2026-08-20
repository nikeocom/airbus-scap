/* Drive the ORIGINAL neuron module (perfne_) of scap_octopus_linux.so directly.
 *
 * Reversed API (Intel Fortran, IA-32):
 *   sefnne_(char *path, int hidden_len)   -- set .pre bank filename
 *   loadne_()                             -- load the bank into module globals
 *   seipne_(int *group, int *code, float *value) -- set one input of a group
 *   perfne_(int *group, void *a2, void *a3, void *a4,
 *           float *c1, float *c2, float *out)    -- evaluate group
 *
 * Queries on stdin, one per line:  GROUP code:value code:value ...
 * Prints "GROUP -> out" per line.  Blank line / EOF ends.
 */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*sefnne_t)(const char *, int);
typedef void (*loadne_t)(void);
typedef void (*seipne_t)(const int *, const int *, const float *);
typedef void (*perfne_t)(const int *, void *, void *, void *,
                         const float *, const float *, float *);

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <libscap.so> <bank.pre>\n", argv[0]);
        return 2;
    }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }

    sefnne_t sefnne = (sefnne_t)dlsym(h, "sefnne_");
    loadne_t loadne = (loadne_t)dlsym(h, "loadne_");
    seipne_t seipne = (seipne_t)dlsym(h, "seipne_");
    perfne_t perfne = (perfne_t)dlsym(h, "perfne_");
    if (!sefnne || !loadne || !seipne || !perfne) {
        fprintf(stderr, "dlsym failed: %s\n", dlerror());
        return 1;
    }

    /* Fortran CHARACTER*(128): blank-padded, hidden length appended. */
    char path[128];
    memset(path, ' ', sizeof(path));
    memcpy(path, argv[2], strlen(argv[2]) < 128 ? strlen(argv[2]) : 128);
    sefnne(path, 128);
    loadne();
    fprintf(stderr, "bank loaded\n");

    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        int group = 0;
        char *p = line;
        if (sscanf(p, "%d", &group) != 1 || group <= 0)
            continue;
        while (*p && *p != ' ') p++;
        while (*p) {
            int code; float val;
            if (sscanf(p, " %d:%f", &code, &val) == 2)
                seipne(&group, &code, &val);
            while (*p == ' ') p++;
            while (*p && *p != ' ') p++;
        }
        static float scratch2[4096], scratch3[4096], scratch4[4096];
        float c1 = 0.0f, c2 = 0.0f, out = -99999.0f;
        memset(scratch2, 0, sizeof(scratch2));
        memset(scratch3, 0, sizeof(scratch3));
        memset(scratch4, 0, sizeof(scratch4));
        perfne(&group, scratch2, scratch3, scratch4, &c1, &c2, &out);
        printf("%d -> %.6f\n", group, out);
        fflush(stdout);
    }
    return 0;
}
