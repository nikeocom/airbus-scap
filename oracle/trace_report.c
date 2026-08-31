/* Records where runscap_ reads each printed number from.
 *
 * A formatted Fortran WRITE opens the record with for_write_seq_fmt and then
 * hands over each item through for_write_seq_fmt_xmit, whose third argument
 * points at the value. Preloading those symbols binds the library's PLT here
 * first, so the pointer can be logged and turned into a link-time address,
 * which names the COMMON block the report is read out of. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Link-time address of runscap_, used to recover the load bias. */
#define RUNSCAP_LINK 0x599c2UL

void scap_fmt_trampoline(void);
void scap_xmit_trampoline(void);

static FILE *report_log;
static void *report_fmt;
static void *report_xmit;
static unsigned long report_bias;
static int report_line;

static void report_init(void)
{
    const char *path = getenv("SCAP_REPORT_FILE");
    report_log = path ? fopen(path, "w") : stderr;
    if (!report_log)
        report_log = stderr;
    setvbuf(report_log, NULL, _IOLBF, 0);
    report_fmt = dlsym(RTLD_NEXT, "for_write_seq_fmt");
    report_xmit = dlsym(RTLD_NEXT, "for_write_seq_fmt_xmit");
    void *anchor = dlsym(RTLD_NEXT, "runscap_");
    if (anchor)
        report_bias = (unsigned long)anchor - RUNSCAP_LINK;
}

/* The label of a line arrives as a character item, so printable bytes are
 * shown as text and everything else as the number the format will consume. */
static void report_item(const void *item)
{
    if ((unsigned long)item <= 0x1000UL) {
        fprintf(report_log, " item=%p", item);
        return;
    }
    unsigned long link = 0;
    if ((unsigned long)item > report_bias)
        link = (unsigned long)item - report_bias;

    char text[41];
    memcpy(text, item, sizeof text - 1);
    text[sizeof text - 1] = '\0';
    int printable = 1;
    for (int i = 0; i < 12; ++i)
        if (text[i] < 0x20 || text[i] > 0x7e)
            printable = 0;

    float value;
    int integer;
    memcpy(&value, item, sizeof value);
    memcpy(&integer, item, sizeof integer);
    fprintf(report_log, " link=%#lx f=%.9g i=%d", link, (double)value, integer);
    if (printable)
        fprintf(report_log, " text='%s'", text);
}

/* The library reaches its COMMON blocks through pointers held in GOT slots, so
 * the blocks live on the heap rather than in .bss and cannot be found at a
 * fixed link-time address. Locating the record a printed value was copied out
 * of therefore means walking the writable mappings and matching on contents. */
static void report_scan(void)
{
    const char *spec = getenv("SCAP_REPORT_FIND");
    if (!spec)
        return;
    float targets[8];
    int count = 0;
    while (*spec && count < 8) {
        targets[count++] = strtof(spec, (char **)&spec);
        while (*spec == ',' || *spec == ' ')
            ++spec;
    }

    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps)
        return;
    char line[512];
    while (fgets(line, sizeof line, maps)) {
        unsigned long lo, hi;
        char perms[8];
        if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perms) != 3)
            continue;
        if (perms[0] != 'r' || perms[1] != 'w')
            continue;
        if (hi - lo > 0x8000000UL)
            continue;
        for (unsigned long a = lo; a + 4 <= hi; a += 4) {
            float value;
            memcpy(&value, (const void *)a, sizeof value);
            for (int t = 0; t < count; ++t) {
                if (value != targets[t])
                    continue;
                fprintf(report_log, "# find %.9g at %#lx (region %#lx, +%#lx)\n",
                        (double)targets[t], a, lo, a - lo);
                /* The library reaches each block through a GOT slot holding a
                 * pointer, so the slot whose pointer sits closest below the
                 * hit names the block and gives the index within it. */
                if (report_bias) {
                    unsigned long best = 0, best_slot = 0;
                    for (unsigned long slot = 0x6dc120UL; slot < 0x6df6d8UL; slot += 4) {
                        unsigned long ptr;
                        memcpy(&ptr, (const void *)(report_bias + slot), sizeof ptr);
                        if (ptr <= a && ptr > best && a - ptr < 0x40000UL) {
                            best = ptr;
                            best_slot = slot;
                        }
                    }
                    if (best)
                        fprintf(report_log,
                                "#   block at GOT %#lx -> %#lx, index %lu\n",
                                best_slot, best, (a - best) / 4);
                }
                /* Print the neighbourhood so the record's layout can be read
                 * off against the report's own line order. */
                const char *around = getenv("SCAP_REPORT_AROUND");
                int span = around ? atoi(around) : 0;
                for (int k = -span; k < span; ++k) {
                    unsigned long at = a + 4 * k;
                    if (at < lo || at + 4 > hi)
                        continue;
                    float v;
                    memcpy(&v, (const void *)at, sizeof v);
                    int iv;
                    memcpy(&iv, (const void *)at, sizeof iv);
                    fprintf(report_log, "#   %+4d %#lx f=%.9g i=%d\n",
                            k, at, (double)v, iv);
                }
            }
        }
    }
    fclose(maps);
}

/* Dumps integers out of a block the library reaches through a GOT slot, named
 * as "slot:offset:count" so a table found in the disassembly can be read with
 * the indices it is addressed by. */
static void report_got(void)
{
    const char *spec = getenv("SCAP_REPORT_GOT");
    if (!spec || !report_bias)
        return;
    unsigned long slot, offset;
    int count;
    if (sscanf(spec, "%lx:%lx:%d", &slot, &offset, &count) != 3)
        return;
    unsigned long block;
    memcpy(&block, (const void *)(report_bias + 0x6dc120UL + slot),
           sizeof block);
    fprintf(report_log, "# got %#lx -> block %#lx\n", slot, block);
    for (int i = 0; i < count; ++i) {
        int value;
        memcpy(&value, (const void *)(block + offset + 4 * i), sizeof value);
        fprintf(report_log, "#   [%d] %d\n", i, value);
    }
}

__attribute__((visibility("hidden")))
void *scap_fmt_enter(void **args)
{
    if (!report_log)
        report_init();
    if (report_line == 12)
        report_got();
    /* Scan once the results are formed: the header lines print before the
     * computation has filled anything in. */
    if (report_line == 12)
        report_scan();
    fprintf(report_log, "\n[%d] write", report_line++);
    report_item(args[5]);
    fputc('\n', report_log);
    return report_fmt;
}

__attribute__((visibility("hidden")))
void *scap_xmit_enter(void **args)
{
    if (!report_log)
        report_init();
    fprintf(report_log, "    xmit");
    report_item(args[2]);
    fputc('\n', report_log);
    return report_xmit;
}

/* The stub keeps the stack untouched for the real routine: it pushes the
 * argument base, calls the logger, pops it, then tail-jumps. eax/ecx/edx are
 * caller-saved in cdecl, so clobbering them is safe. */
asm(".text\n"
    ".globl for_write_seq_fmt\n"
    ".type for_write_seq_fmt,@function\n"
    "for_write_seq_fmt:\n"
    "  leal 4(%esp), %eax\n"
    "  pushl %eax\n"
    "  call scap_fmt_enter\n"
    "  addl $4, %esp\n"
    "  jmp *%eax\n"
    ".globl for_write_seq_fmt_xmit\n"
    ".type for_write_seq_fmt_xmit,@function\n"
    "for_write_seq_fmt_xmit:\n"
    "  leal 4(%esp), %eax\n"
    "  pushl %eax\n"
    "  call scap_xmit_enter\n"
    "  addl $4, %esp\n"
    "  jmp *%eax\n");
