/* Debugging aids for platform runs: symbols from build/doom.map, a
 * disassembler, crash reports, checked execution and a PC profiler. */
#ifndef PYRO_DEBUG_H
#define PYRO_DEBUG_H

#include "pyro32.h"

typedef struct {
    uint32_t addr;
    char *name;
} pyro_symbol;

typedef struct {
    pyro_symbol *code, *data;   /* sorted by address */
    size_t ncode, ndata;

    /* Checked execution (pyro_debug_run). */
    uint32_t *calls;            /* shadow call stack: PCs of CALL/CALLR */
    size_t depth, capacity;
    int stack_armed;            /* SP has entered the stack region */
    uint32_t min_sp;            /* lowest SP seen inside the stack region (0: none) */
    size_t max_depth;           /* deepest shadow call stack */
    char error[200];            /* set when a check stops the run */
    uint32_t trace_lo, trace_hi; /* log stores into [lo, hi) while trace_on */
    int trace_on;

    uint64_t *samples;          /* per code symbol, plus one for "unknown" */
    uint64_t nsamples;
} pyro_debug;

/* Read "code|data ADDR NAME" lines. Missing file: 0 with no symbols. */
int pyro_debug_load_map(pyro_debug *d, const char *path);
void pyro_debug_free(pyro_debug *d);

/* "name+0x1c" or "00001234" when no symbol is known. */
void pyro_debug_where(const pyro_debug *d, int code, uint32_t addr, char *out, size_t n);
void pyro_disasm(uint32_t pc, uint32_t instr, char *out, size_t n);

/* Step with checks: shadow call stack, SP inside the stack region once it
 * got there, no loads or stores to the reserved null page. A failed check
 * sets d->error and returns PYRO_STOPPED before the bad access commits. */
pyro_status pyro_debug_run(pyro_debug *d, pyro_machine *m, uint64_t budget);

void pyro_debug_sample(pyro_debug *d, uint32_t pc);
void pyro_debug_profile(const pyro_debug *d, FILE *out, int top);
/* PC, instruction, registers and (after pyro_debug_run) the call stack. */
void pyro_debug_report(const pyro_debug *d, const pyro_machine *m, FILE *out);

#endif
