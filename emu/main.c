/* pyro32emu: run a native Pyro-32 hex image (as written by pyro32/cc.py or
 * isa.Program.save) in the same machine as pyro32/tb.sv. */
#include "pyro32.h"
#include "../pyro32/include/pyro_platform.h"

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static const char usage[] =
    "usage: pyro32emu [options] image.hex\n"
    "  --full             16 MiB RAM and matching .data.hex image\n"
    "  --ram BYTES        data RAM size, K/M suffix allowed (default 64K, as tb.sv)\n"
    "  --data FILE@ADDR   preload RAM with hex words at byte address ADDR\n"
    "  --max-cycles N     stop after N cycles; 0 = unlimited (default; tb.sv uses 100000)\n"
    "  --trace FILE       per-cycle trace in emu/trace_tb.sv format ('-' = stdout)\n"
    "  --strict-uninit    stop at the first load of never-written RAM (X in tb.sv)\n"
    "  --expect HEX       exit 0 only if HALT returns this value\n";

static int bad_usage(const char *why)
{
    fprintf(stderr, "pyro32emu: %s\n%s", why, usage);
    return 2;
}

static int parse_u64(const char *s, unsigned long long *out)
{
    char *end;
    unsigned long long v = strtoull(s, &end, 0);
    if (end == s)
        return -1;
    if (*end == 'K' || *end == 'k') v <<= 10, end++;
    else if (*end == 'M' || *end == 'm') v <<= 20, end++;
    *out = v;
    return *end ? -1 : 0;
}

int main(int argc, char **argv)
{
    unsigned long long ram = 65536, max_cycles = 0, expect = 0;
    const char *image = NULL, *trace = NULL, *data[16];
    int full = 0, ndata = 0, strict = 0, have_expect = 0;
#ifdef _WIN32
    /* Byte-exact console output and traces, as on the other hosts. pyro32emu stays
     * main.c + pyro32.c only, which scripts such as pyro32/full_test.py rely on. */
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        int more = i + 1 < argc;
        if (!strcmp(o, "--full")) {
            full = 1;
        } else if (!strcmp(o, "--ram") && more) {
            if (parse_u64(argv[++i], &ram) || ram > 0xffffffffull)
                return bad_usage("bad --ram");
        } else if (!strcmp(o, "--max-cycles") && more) {
            if (parse_u64(argv[++i], &max_cycles))
                return bad_usage("bad --max-cycles");
        } else if (!strcmp(o, "--expect") && more) {
            char *end;
            expect = strtoull(argv[++i], &end, 16);
            if (*end || expect > 0xffffffffull)
                return bad_usage("bad --expect");
            have_expect = 1;
        } else if (!strcmp(o, "--data") && more) {
            if (ndata == 16)
                return bad_usage("too many --data");
            data[ndata++] = argv[++i];
        } else if (!strcmp(o, "--trace") && more) {
            trace = argv[++i];
        } else if (!strcmp(o, "--strict-uninit")) {
            strict = 1;
        } else if (o[0] == '-' || image) {
            return bad_usage(o[0] == '-' ? "unknown option" : "one image only");
        } else {
            image = o;
        }
    }
    if (!image)
        return bad_usage("no image");

    char companion[4096];
    if (full) {
        size_t n = strlen(image);
        if (ndata || n < 4 || strcmp(image+n-4, ".hex") || n+8 >= sizeof companion)
            return bad_usage("--full requires a .hex path without --data");
        ram = PYRO_RAM_SIZE;
        memcpy(companion, image, n-4);
        strcpy(companion+n-4, ".data.hex@0");
        data[ndata++] = companion;
    }
    pyro_machine m;
    if (pyro_init(&m, (uint32_t)ram))
        return bad_usage("RAM size must be a nonzero multiple of 4");
    m.strict_uninit = strict;
    if (pyro_load_hex(&m, image, 0, 0)) {
        fprintf(stderr, "pyro32emu: cannot load %s\n", image);
        return 2;
    }
    if (full && m.code_words > PYRO_ROM_SIZE/4)
        return bad_usage("image exceeds platform ROM");
    for (int i = 0; i < ndata; i++) {
        char path[4096];
        const char *at = strrchr(data[i], '@');
        unsigned long long base;
        if (!at || (size_t)(at - data[i]) >= sizeof path || parse_u64(at + 1, &base) ||
            base % 4 || base >= ram)
            return bad_usage("--data needs FILE@ADDR with ADDR word aligned inside RAM");
        memcpy(path, data[i], at - data[i]);
        path[at - data[i]] = 0;
        if (full) m.ram_size = PYRO_HEAP_BASE;
        if (pyro_load_hex(&m, path, 1, (uint32_t)base)) {
            fprintf(stderr, "pyro32emu: cannot load %s into RAM\n", path);
            return 2;
        }
    }
    if (full) m.ram_size = PYRO_RAM_SIZE;
    if (trace) {
        m.trace = strcmp(trace, "-") ? fopen(trace, "wb") : stdout;
        if (!m.trace) {
            fprintf(stderr, "pyro32emu: cannot write %s\n", trace);
            return 2;
        }
    }

    pyro_status s = pyro_run(&m, max_cycles);
    uint32_t pc = m.pc, in = (pc >> 2) < m.code_words ? m.code[pc >> 2] : 0;
    FILE *out = trace && m.trace == stdout ? stderr : stdout;
    int ok = 0;
    switch (s) {
    case PYRO_HALTED:
        fprintf(out, "result=%08x cycles=%llu\n", m.result, (unsigned long long)m.cycles);
        ok = !have_expect || m.result == expect;
        if (!ok)
            fprintf(out, "expected %08llx\n", expect);
        break;
    case PYRO_FAULT:
        fprintf(out, "fault at %08x: %08x (%s)\n", pc, in, pyro_fault_name(m.fault));
        break;
    case PYRO_FETCH_ERROR:
        fprintf(out, "bad PC %08x\n", pc);
        break;
    case PYRO_BUS_ERROR:
        fprintf(out, "bad data address %08x at pc %08x\n", m.bad_addr, pc);
        break;
    case PYRO_UNINIT:
        fprintf(out, "uninitialized load from %08x at pc %08x\n", m.bad_addr, pc);
        break;
    case PYRO_STOPPED: /* no devices are mapped here */
    case PYRO_RUNNING:
        fprintf(out, "timeout after %llu cycles\n", (unsigned long long)m.cycles);
        if (m.trace)
            fprintf(m.trace, "TIMEOUT %llu\n", (unsigned long long)m.cycles);
        break;
    }
    if (m.uninit_reads)
        fprintf(stderr, "warning: %llu loads used uninitialized RAM; first at pc %08x addr %08x\n",
                (unsigned long long)m.uninit_reads, m.uninit_pc, m.uninit_addr);
    if (m.trace && m.trace != stdout)
        fclose(m.trace);
    pyro_free(&m);
    return ok ? 0 : 1;
}
