/* Pyro-32 reference emulator: architectural model of pyro32/pyro32.sv.
 *
 * One call to pyro_step() is one RTL clock cycle. The memory system mirrors
 * pyro32/tb.sv: a separate code ROM fetched at byte address PC, and a data bus
 * that sees word-aligned reads and strobed word writes (addr, wdata, wstrb),
 * exactly as the core drives its ports. RAM occupies [0, ram_size); devices
 * may claim other ranges. */
#ifndef PYRO32_H
#define PYRO32_H

#include <stdint.h>
#include <stdio.h>

enum {
    OP_LI, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_AND, OP_OR, OP_XOR,
    OP_JMP, OP_BEQ, OP_BNE, OP_LOAD, OP_STORE, OP_ADDI, OP_LUI,
    OP_SHL, OP_SHR, OP_SAR, OP_SLT, OP_SLTU, OP_SDIV, OP_REM,
    OP_SREM, OP_LB, OP_LBU, OP_LH, OP_LHU, OP_SB, OP_SH,
    OP_CALL, OP_JR, OP_HALT, OP_MULH, OP_CALLR, OP_COUNT
};

typedef enum {
    PYRO_RUNNING,     /* cycle budget used up; call pyro_run() again */
    PYRO_HALTED,      /* HALT Rd: result holds Rd */
    PYRO_FAULT,       /* the core's fault output; fault holds the cause */
    PYRO_FETCH_ERROR, /* PC outside the code image ("bad PC" in tb.sv) */
    PYRO_BUS_ERROR,   /* load/store outside RAM and devices ("bad data address") */
    PYRO_UNINIT,      /* strict_uninit: a load used RAM bytes never written */
    PYRO_STOPPED,     /* a device asked to end the run after this instruction */
} pyro_status;

/* A device callback may set m->device_signal to refuse the access, which
 * becomes PYRO_BUS_ERROR without retiring the instruction, or to retire it
 * and return PYRO_STOPPED from pyro_step(). The core clears the signal. */
enum { PYRO_DEVICE_OK, PYRO_DEVICE_REFUSE, PYRO_DEVICE_STOP };

typedef enum {
    PYRO_FAULT_NONE,
    PYRO_FAULT_ILLEGAL,   /* opcode 34..63 */
    PYRO_FAULT_PC_ALIGN,  /* JR/CALLR target not a multiple of 4 */
    PYRO_FAULT_MEM_ALIGN, /* LOAD/STORE addr%4, LH/LHU/SH addr%2 */
    PYRO_FAULT_DIV_ZERO,  /* DIV/SDIV/REM/SREM with Rb == 0 */
} pyro_fault;

typedef struct pyro_machine pyro_machine;

/* A memory-mapped device. offset is relative to base and word aligned; reads
 * return the whole little-endian word (the core extracts bytes and halves),
 * writes carry the same wdata/wstrb the RTL puts on its bus. Reads are only
 * issued by load instructions, so a read may have side effects (FIFO pop). */
typedef struct {
    const char *name;
    uint32_t base, size; /* both multiples of 4 */
    void *ctx;
    uint32_t (*read)(pyro_machine *m, void *ctx, uint32_t offset);
    void (*write)(pyro_machine *m, void *ctx, uint32_t offset, uint32_t wdata, unsigned wstrb);
} pyro_device;

#define PYRO_MAX_DEVICES 8

struct pyro_machine {
    uint32_t pc, r[8];      /* r[0] is never written */
    uint64_t cycles;        /* retired instructions == RTL clock cycles */

    uint32_t *code;         /* code ROM, word indexed by PC/4 */
    uint32_t code_words, code_capacity;
    uint8_t *ram, *ram_init; /* ram_init[i] != 0 once byte i was written */
    uint32_t ram_size;
    pyro_device dev[PYRO_MAX_DEVICES];
    int ndev, device_signal;

    int strict_uninit;      /* stop with PYRO_UNINIT instead of counting */
    uint64_t uninit_reads;  /* loads that used never-written RAM (X in tb.sv) */
    uint32_t uninit_pc, uninit_addr; /* the first such load */
    FILE *trace;            /* per-cycle trace, format shared with trace_tb.sv */

    /* Details of the last stop. */
    uint32_t result;        /* HALT: Rd */
    pyro_fault fault;
    uint32_t bad_addr;      /* BUS_ERROR / UNINIT: data address */
};

int pyro_init(pyro_machine *m, uint32_t ram_size);  /* 0 on success */
void pyro_free(pyro_machine *m);
void pyro_reset(pyro_machine *m);                   /* registers and PC = 0 */
int pyro_map(pyro_machine *m, const pyro_device *d); /* 0 on success */

/* Load a $readmemh-style file (hex words, // comments, @word-address).
 * into: 0 = code ROM (grows the image), 1 = RAM at byte address base. */
int pyro_load_hex(pyro_machine *m, const char *path, int into_ram, uint32_t base);

pyro_status pyro_step(pyro_machine *m);
/* Run up to budget cycles (0 = unlimited). Frontends poll host input and
 * present frames between calls. */
pyro_status pyro_run(pyro_machine *m, uint64_t budget);

const char *pyro_fault_name(pyro_fault f);
extern const char *const pyro_op_names[OP_COUNT];

#endif
