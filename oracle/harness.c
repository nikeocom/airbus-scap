/* Oracle harness: dlopen the original SCAP OCTOPUS 32-bit Linux library and
 * run a .IN case through the exported Fortran entry runscap_(path, len).
 * The library writes <path minus .IN>.OUT next to the input, like the
 * Windows DLL used for the golden "DLL test" fixtures.
 *
 * Build (inside an i386 Linux container):
 *   gcc -o harness harness.c -ldl
 * Run:
 *   ./harness ./scap_octopus_linux.so /work/oracle/run/TEST_1.IN
 */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <libscap.so> <case.IN>\n", argv[0]);
        return 2;
    }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!h) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 1;
    }
    /* Intel Fortran on IA-32: CHARACTER args pass the pointer in place and
     * append the length as a hidden int argument at the end. */
    void (*runscap)(const char *, int) = (void (*)(const char *, int))dlsym(h, "runscap_");
    if (!runscap) {
        fprintf(stderr, "dlsym runscap_ failed: %s\n", dlerror());
        return 1;
    }
    fprintf(stderr, "calling runscap_(\"%s\", %d)\n", argv[2], (int)strlen(argv[2]));
    runscap(argv[2], (int)strlen(argv[2]));
    fprintf(stderr, "runscap_ returned\n");
    return 0;
}
