#include "debug.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>

static char *copy_string(const char *s)        /* strdup is not ISO C */
{
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    return out ? memcpy(out, s, n) : NULL;
}

static int by_addr(const void *a, const void *b)
{
    const pyro_symbol *x = a, *y = b;
    return x->addr < y->addr ? -1 : x->addr > y->addr;
}

int pyro_debug_load_map(pyro_debug *d, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char kind[8], name[256];
    unsigned addr;
    size_t cap[2] = {0, 0};
    while (fscanf(f, "%7s %x %255s", kind, &addr, name) == 3) {
        int code = !strcmp(kind, "code");
        pyro_symbol **list = code ? &d->code : &d->data;
        size_t *n = code ? &d->ncode : &d->ndata;
        if (*n == cap[code]) {
            cap[code] = cap[code] ? cap[code] * 2 : 1024;
            pyro_symbol *grown = realloc(*list, cap[code] * sizeof **list);
            if (!grown) {
                fclose(f);
                return -1;
            }
            *list = grown;
        }
        (*list)[(*n)++] = (pyro_symbol){addr, copy_string(name)};
    }
    fclose(f);
    qsort(d->code, d->ncode, sizeof *d->code, by_addr);
    qsort(d->data, d->ndata, sizeof *d->data, by_addr);
    d->samples = calloc(d->ncode + 1, sizeof *d->samples);
    return d->samples ? 0 : -1;
}

void pyro_debug_free(pyro_debug *d)
{
    for (size_t i = 0; i < d->ncode; i++)
        free(d->code[i].name);
    for (size_t i = 0; i < d->ndata; i++)
        free(d->data[i].name);
    free(d->code);
    free(d->data);
    free(d->calls);
    free(d->samples);
    memset(d, 0, sizeof *d);
}

/* Index of the last symbol at or below addr, or n if none. */
static size_t lookup(const pyro_symbol *s, size_t n, uint32_t addr)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (s[mid].addr <= addr)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo ? lo - 1 : n;
}

void pyro_debug_where(const pyro_debug *d, int code, uint32_t addr, char *out, size_t n)
{
    const pyro_symbol *s = code ? d->code : d->data;
    size_t count = code ? d->ncode : d->ndata;
    size_t i = lookup(s, count, addr);
    /* Data symbols only describe the static image. */
    if (i == count || (!code && addr >= PYRO_HEAP_BASE))
        snprintf(out, n, "%08x", addr);
    else if (addr == s[i].addr)
        snprintf(out, n, "%08x %s", addr, s[i].name);
    else
        snprintf(out, n, "%08x %s+0x%x", addr, s[i].name, addr - s[i].addr);
}

void pyro_disasm(uint32_t pc, uint32_t in, char *out, size_t n)
{
    unsigned op = in >> 26, rd = in >> 23 & 7, ra = in >> 20 & 7, rb = in >> 17 & 7;
    int32_t imm = (int32_t)(in << 12) >> 12;
    if (op >= OP_COUNT) {
        snprintf(out, n, ".word %08x (illegal)", in);
        return;
    }
    const char *name = pyro_op_names[op];
    switch (op) {
    case OP_LI:   snprintf(out, n, "%s r%u, %d", name, rd, imm); break;
    case OP_LUI:  snprintf(out, n, "%s r%u, 0x%05x", name, rd, in & 0xfffff); break;
    case OP_ADDI: snprintf(out, n, "%s r%u, r%u, %d", name, rd, ra, imm); break;
    case OP_LOAD: case OP_LB: case OP_LBU: case OP_LH: case OP_LHU:
    case OP_STORE: case OP_SB: case OP_SH:
        snprintf(out, n, "%s r%u, %d(r%u)", name, rd, imm, ra); break;
    case OP_BEQ: case OP_BNE:
        snprintf(out, n, "%s r%u, r%u, %08x", name, rd, ra, pc + 4 + (uint32_t)imm * 4); break;
    case OP_JMP: case OP_CALL:
        snprintf(out, n, "%s %08x", name, (in & 0x3ffffff) << 2); break;
    case OP_JR: case OP_CALLR: snprintf(out, n, "%s r%u", name, ra); break;
    case OP_HALT: snprintf(out, n, "%s r%u", name, rd); break;
    default:      snprintf(out, n, "%s r%u, r%u, r%u", name, rd, ra, rb); break;
    }
}

static int checks_fail(pyro_debug *d, const pyro_machine *m, uint32_t in)
{
    unsigned op = in >> 26;
    if ((op == OP_LOAD || op == OP_STORE || (op >= OP_LB && op <= OP_SH))) {
        uint32_t addr = m->r[in >> 20 & 7] + (uint32_t)((int32_t)(in << 12) >> 12);
        if (addr < PYRO_NULL_GUARD) {
            snprintf(d->error, sizeof d->error, "%s of address %08x in the reserved null page",
                     op == OP_STORE || op == OP_SB || op == OP_SH ? "store" : "load", addr);
            return 1;
        }
        if (d->trace_on && (op == OP_STORE || op == OP_SB || op == OP_SH) &&
            addr < d->trace_hi && addr + (op == OP_STORE ? 4 : op == OP_SH ? 2 : 1) > d->trace_lo) {
            char where[300];
            pyro_debug_where(d, 1, m->pc, where, sizeof where);
            fprintf(stderr, "store %08x value %08x at %s", addr, m->r[in >> 23 & 7], where);
            for (size_t i = d->depth, n = 0; i-- > 0 && n < 3; n++) {
                pyro_debug_where(d, 1, d->calls[i], where, sizeof where);
                fprintf(stderr, " < %s", where);
            }
            fputc('\n', stderr);
        }
    }
    return 0;
}

static void track_calls(pyro_debug *d, const pyro_machine *m, uint32_t pc, uint32_t in)
{
    unsigned op = in >> 26;
    if (op == OP_CALL || op == OP_CALLR) {
        if (d->depth == d->capacity) {
            size_t cap = d->capacity ? d->capacity * 2 : 256;
            uint32_t *grown = realloc(d->calls, cap * sizeof *grown);
            if (!grown)
                return;
            d->calls = grown;
            d->capacity = cap;
        }
        d->calls[d->depth++] = pc;
        if (d->depth > d->max_depth)
            d->max_depth = d->depth;
    } else if (op == OP_JR) {
        /* A return pops to the matching call; other indirect jumps keep the stack. */
        for (size_t i = d->depth; i-- > 0;)
            if (d->calls[i] + 4 == m->pc) {
                d->depth = i;
                break;
            }
    }
    uint32_t sp = m->r[6];
    int inside = sp >= PYRO_HEAP_END && sp <= PYRO_STACK_TOP;
    if (inside) {
        d->stack_armed = 1;
        if (!d->min_sp || sp < d->min_sp)
            d->min_sp = sp;
    }
    else if (d->stack_armed)
        snprintf(d->error, sizeof d->error, "SP %08x left the stack region %08x-%08x",
                 sp, PYRO_HEAP_END, PYRO_STACK_TOP);
}

pyro_status pyro_debug_run(pyro_debug *d, pyro_machine *m, uint64_t budget)
{
    pyro_status s = PYRO_RUNNING;
    const int unlimited = !budget;
    while (s == PYRO_RUNNING && (unlimited || budget--)) {
        uint32_t pc = m->pc;
        if ((pc >> 2) >= m->code_words)
            return pyro_step(m);
        uint32_t in = m->code[pc >> 2];
        if (checks_fail(d, m, in))
            return PYRO_STOPPED;
        s = pyro_step(m);
        if (s == PYRO_RUNNING || s == PYRO_STOPPED) {
            track_calls(d, m, pc, in);
            if (d->error[0])
                return PYRO_STOPPED;
        }
    }
    return s;
}

void pyro_debug_sample(pyro_debug *d, uint32_t pc)
{
    if (!d->samples)
        return;
    d->samples[lookup(d->code, d->ncode, pc)]++;
    d->nsamples++;
}

void pyro_debug_profile(const pyro_debug *d, FILE *out, int top)
{
    if (!d->nsamples)
        return;
    size_t n = d->ncode + 1;
    size_t *order = malloc(n * sizeof *order);
    if (!order)
        return;
    for (size_t i = 0; i < n; i++)
        order[i] = i;
    for (int k = 0; k < top && (size_t)k < n; k++) { /* partial selection sort */
        size_t best = (size_t)k;
        for (size_t i = (size_t)k + 1; i < n; i++)
            if (d->samples[order[i]] > d->samples[order[best]])
                best = i;
        size_t t = order[k]; order[k] = order[best]; order[best] = t;
        uint64_t c = d->samples[order[k]];
        if (!c)
            break;
        fprintf(out, "%6.2f%%  %s\n", 100.0 * (double)c / (double)d->nsamples,
                order[k] < d->ncode ? d->code[order[k]].name : "(no symbol)");
    }
    free(order);
}

void pyro_debug_report(const pyro_debug *d, const pyro_machine *m, FILE *out)
{
    char where[300], text[64];
    uint32_t pc = m->pc;
    pyro_debug_where(d, 1, pc, where, sizeof where);
    if ((pc >> 2) < m->code_words) {
        pyro_disasm(pc, m->code[pc >> 2], text, sizeof text);
        fprintf(out, "  pc %s: %s\n", where, text);
    } else {
        fprintf(out, "  pc %s (outside the %u-word code image)\n", where, m->code_words);
    }
    fprintf(out, "  r1 %08x  r2 %08x  r3 %08x  r4 %08x\n  r5 %08x  sp %08x  lr %08x  cycles %llu\n",
            m->r[1], m->r[2], m->r[3], m->r[4], m->r[5], m->r[6], m->r[7],
            (unsigned long long)m->cycles);
    pyro_debug_where(d, 1, m->r[7], where, sizeof where);
    fprintf(out, "  lr %s\n", where);
    if (d->depth) {
        fprintf(out, "  call stack (innermost first):\n");
        for (size_t i = d->depth, shown = 0; i-- > 0 && shown < 40; shown++) {
            pyro_debug_where(d, 1, d->calls[i], where, sizeof where);
            fprintf(out, "    %s\n", where);
        }
    }
}
