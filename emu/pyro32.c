/* Pyro-32 reference emulator core. Semantics follow pyro32/pyro32.sv at
 * 6722dc9 line by line; comments note where C needs care to match Icarus. */
#include "pyro32.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

const char *const pyro_op_names[OP_COUNT] = {
    "LI", "ADD", "SUB", "MUL", "DIV", "AND", "OR", "XOR",
    "JMP", "BEQ", "BNE", "LOAD", "STORE", "ADDI", "LUI",
    "SHL", "SHR", "SAR", "SLT", "SLTU", "SDIV", "REM",
    "SREM", "LB", "LBU", "LH", "LHU", "SB", "SH",
    "CALL", "JR", "HALT", "MULH", "CALLR",
};

const char *pyro_fault_name(pyro_fault f)
{
    static const char *const names[] = {
        "none", "illegal opcode", "misaligned jump target",
        "misaligned data access", "division by zero",
    };
    return (unsigned)f < sizeof names / sizeof *names ? names[f] : "?";
}

int pyro_init(pyro_machine *m, uint32_t ram_size)
{
    memset(m, 0, sizeof *m);
    if (!ram_size || ram_size % 4)
        return -1;
    m->ram = calloc(ram_size, 1);
    m->ram_init = calloc(ram_size, 1);
    m->ram_size = ram_size;
    return m->ram && m->ram_init ? 0 : -1;
}

void pyro_free(pyro_machine *m)
{
    free(m->code);
    free(m->ram);
    free(m->ram_init);
    memset(m, 0, sizeof *m);
}

void pyro_reset(pyro_machine *m)
{
    m->pc = 0;
    memset(m->r, 0, sizeof m->r);
    m->cycles = 0;
}

int pyro_map(pyro_machine *m, const pyro_device *d)
{
    uint64_t end = (uint64_t)d->base + d->size;
    if (m->ndev == PYRO_MAX_DEVICES || !d->size || (d->base | d->size) % 4 ||
        end > 1ull << 32 || d->base < m->ram_size)
        return -1;
    for (int i = 0; i < m->ndev; i++)
        if (d->base < (uint64_t)m->dev[i].base + m->dev[i].size && m->dev[i].base < end)
            return -1;
    m->dev[m->ndev++] = *d;
    return 0;
}

static pyro_device *find_device(pyro_machine *m, uint32_t addr)
{
    for (int i = 0; i < m->ndev; i++)
        if (addr - m->dev[i].base < m->dev[i].size)
            return &m->dev[i];
    return NULL;
}

/* ---- loader: the subset of $readmemh that our hex files use ---- */

static int store_word(pyro_machine *m, int into_ram, uint32_t base, uint64_t index, uint32_t w)
{
    if (into_ram) {
        uint64_t at = base + index * 4;
        if (at + 4 > m->ram_size)
            return -1;
        for (int i = 0; i < 4; i++) {
            m->ram[at + i] = (uint8_t)(w >> 8 * i);
            m->ram_init[at + i] = 1;
        }
        return 0;
    }
    if (index >= 1u << 30)
        return -1;
    if (index >= m->code_words) {
        if (index >= m->code_capacity) {
            uint32_t cap = m->code_capacity ? m->code_capacity : 256;
            while (cap <= index) cap *= 2;
            uint32_t *grown = realloc(m->code, cap * sizeof *grown);
            if (!grown) return -1;
            m->code = grown;
            m->code_capacity = cap;
        }
        memset(m->code + m->code_words, 0, (index + 1 - m->code_words) * sizeof *m->code);
        m->code_words = (uint32_t)index + 1;
    }
    m->code[index] = w;
    return 0;
}

int pyro_load_hex(pyro_machine *m, const char *path, int into_ram, uint32_t base)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    uint64_t index = 0;
    int c, err = 0;
    while (!err && (c = fgetc(f)) != EOF) {
        if (isspace(c))
            continue;
        if (c == '/') {
            if (fgetc(f) != '/') { err = -1; break; }
            while ((c = fgetc(f)) != EOF && c != '\n') {}
            continue;
        }
        int is_addr = c == '@';
        if (is_addr)
            c = fgetc(f);
        uint64_t v = 0;
        int digits = 0;
        for (; c != EOF && (isxdigit(c) || c == '_'); c = fgetc(f)) {
            if (c == '_')
                continue;
            v = v << 4 | (uint64_t)(isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10));
            digits++;
        }
        if (!digits || digits > 8 || (c != EOF && !isspace(c)))
            err = -1;
        else if (is_addr)
            index = v;
        else
            err = store_word(m, into_ram, base, index++, (uint32_t)v);
    }
    fclose(f);
    return err;
}

/* ---- data bus ---- */

/* addr is word aligned. Returns 0 if nothing answers (testbench "bad data address")
 * or a device refuses, 2 if a device asks to stop, else 1. */
static int device_result(pyro_machine *m)
{
    int signal = m->device_signal;
    m->device_signal = PYRO_DEVICE_OK;
    return signal == PYRO_DEVICE_REFUSE ? 0 : signal == PYRO_DEVICE_STOP ? 2 : 1;
}

static int bus_read(pyro_machine *m, uint32_t addr, uint32_t *word)
{
    if (addr < m->ram_size) {
        const uint8_t *p = m->ram + addr;
        *word = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
        return 1;
    }
    pyro_device *d = find_device(m, addr);
    if (!d || !d->read)
        return 0;
    *word = d->read(m, d->ctx, addr - d->base);
    return device_result(m);
}

static int bus_write(pyro_machine *m, uint32_t addr, uint32_t wdata, unsigned wstrb)
{
    if (addr < m->ram_size) {
        for (int i = 0; i < 4; i++)
            if (wstrb >> i & 1) {
                m->ram[addr + i] = (uint8_t)(wdata >> 8 * i);
                m->ram_init[addr + i] = 1;
            }
        return 1;
    }
    pyro_device *d = find_device(m, addr);
    if (!d || !d->write)
        return 0;
    d->write(m, d->ctx, addr - d->base, wdata, wstrb);
    return device_result(m);
}

/* ---- one clock cycle ---- */

static pyro_status stop(pyro_machine *m, pyro_status s, const char *fmt, uint32_t x, uint32_t y)
{
    if (m->trace) {
        fprintf(m->trace, fmt, x, y);
        fprintf(m->trace, " %llu\n", (unsigned long long)m->cycles);
    }
    return s;
}

pyro_status pyro_step(pyro_machine *m)
{
    const uint32_t pc = m->pc; /* always word aligned: misaligned targets fault */
    if ((pc >> 2) >= m->code_words)
        return stop(m, PYRO_FETCH_ERROR, "FETCH %08x", pc, 0);

    const uint32_t in = m->code[pc >> 2];
    const unsigned op = in >> 26, rd = in >> 23 & 7, ra = in >> 20 & 7, rb = in >> 17 & 7;
    const uint32_t imm = (uint32_t)((int32_t)(in << 12) >> 12); /* instr[19:0], overlaps rb */
    const uint32_t a = m->r[ra], b = m->r[rb], d = m->r[rd];
    const uint32_t addr = a + imm, seq = pc + 4;
    uint32_t value = 0, next = seq;
    unsigned dest = rd, lanes = 0;
    int write = 1, reading = 0;
    pyro_fault fault = PYRO_FAULT_NONE;

    switch (op) {
    case OP_LI:   value = imm; break;
    case OP_ADD:  value = a + b; break;
    case OP_SUB:  value = a - b; break;
    case OP_MUL:  value = a * b; break;
    case OP_DIV:  if (b) value = a / b; break;
    case OP_AND:  value = a & b; break;
    case OP_OR:   value = a | b; break;
    case OP_XOR:  value = a ^ b; break;
    case OP_ADDI: value = addr; break;
    case OP_LUI:  value = imm << 12; break;
    case OP_SHL:  value = a << (b & 31); break;
    case OP_SHR:  value = a >> (b & 31); break;
    case OP_SAR:  value = (uint32_t)((int32_t)a >> (b & 31)); break;
    case OP_SLT:  value = (int32_t)a < (int32_t)b; break;
    case OP_SLTU: value = a < b; break;
    /* Icarus wraps INT_MIN / -1 to INT_MIN and gives INT_MIN % -1 == 0; both are UB in C. */
    case OP_SDIV:
        if (b) value = b == 0xffffffffu ? 0u - a : (uint32_t)((int32_t)a / (int32_t)b);
        break;
    case OP_REM:  if (b) value = a % b; break;
    case OP_SREM:
        if (b) value = b == 0xffffffffu ? 0 : (uint32_t)((int32_t)a % (int32_t)b);
        break;
    case OP_MULH: value = (uint32_t)((uint64_t)((int64_t)(int32_t)a * (int32_t)b) >> 32); break;
    case OP_LOAD: case OP_LB: case OP_LBU: case OP_LH: case OP_LHU:
        reading = 1;
        break;
    case OP_STORE: write = 0; lanes = 15; break;
    case OP_SB:    write = 0; lanes = 1; break;
    case OP_SH:    write = 0; lanes = 3; break;
    case OP_JMP:   write = 0; next = (in & 0x3ffffff) << 2; break;
    case OP_CALL:  dest = 7; value = seq; next = (in & 0x3ffffff) << 2; break;
    case OP_JR:    write = 0; next = a; break;
    case OP_CALLR: dest = 7; value = seq; next = a; break;
    case OP_BEQ: case OP_BNE: /* compares Rd with Ra; offset counts words from PC+4 */
        write = 0;
        if ((d == a) == (op == OP_BEQ))
            next = seq + (imm << 2);
        break;
    case OP_HALT: write = 0; break;
    default: fault = PYRO_FAULT_ILLEGAL; break;
    }

    /* The RTL fault expression. */
    if (fault)
        ;
    else if (next & 3)
        fault = PYRO_FAULT_PC_ALIGN;
    else if (((op == OP_LOAD || op == OP_STORE) && (addr & 3)) ||
             ((op == OP_LH || op == OP_LHU || op == OP_SH) && (addr & 1)))
        fault = PYRO_FAULT_MEM_ALIGN;
    else if ((op == OP_DIV || op == OP_SDIV || op == OP_REM || op == OP_SREM) && !b)
        fault = PYRO_FAULT_DIV_ZERO;
    if (fault)
        reading = 0, lanes = 0; /* reading and wstrb are gated by !fault */

    const unsigned shift = (addr & 3) * 8, wstrb = (lanes << (addr & 3)) & 15;
    const uint32_t wdata = d << shift, word_addr = addr & ~3u;

    if (m->trace) {
        fprintf(m->trace, "%08x %08x %08x %08x %08x %08x %08x %08x %08x", pc, in,
                m->r[1], m->r[2], m->r[3], m->r[4], m->r[5], m->r[6], m->r[7]);
        if (reading)
            fprintf(m->trace, " R %08x", addr);
        if (wstrb)
            fprintf(m->trace, " W %08x %x %08x", addr, wstrb, wdata);
        fputc('\n', m->trace);
    }
    if (fault) {
        m->fault = fault;
        return stop(m, PYRO_FAULT, "FAULT %08x %08x", pc, in);
    }
    if (op == OP_HALT) {
        m->result = d;
        return stop(m, PYRO_HALTED, "HALT %08x", d, 0);
    }

    int bus = 1;
    if (reading) {
        uint32_t word;
        if (!(bus = bus_read(m, word_addr, &word))) {
            m->bad_addr = addr;
            return stop(m, PYRO_BUS_ERROR, "BUSERR %08x", addr, 0);
        }
        /* ram_init bytes are 0 or 1; accesses are aligned to their size. */
        const uint8_t *init = addr < m->ram_size ? m->ram_init + addr : NULL;
        if (init && !(op == OP_LOAD ? init[0] & init[1] & init[2] & init[3]
                      : op == OP_LH || op == OP_LHU ? init[0] & init[1] : init[0])) {
            if (m->strict_uninit) {
                m->bad_addr = addr;
                return stop(m, PYRO_UNINIT, "UNINIT %08x", addr, 0);
            }
            if (!m->uninit_reads++)
                m->uninit_pc = pc, m->uninit_addr = addr;
        }
        const uint32_t part = word >> shift;
        switch (op) {
        case OP_LOAD: value = word; break;
        case OP_LB:   value = (uint32_t)(int32_t)(int8_t)part; break;
        case OP_LBU:  value = part & 0xff; break;
        case OP_LH:   value = (uint32_t)(int32_t)(int16_t)part; break;
        default:      value = part & 0xffff; break;
        }
    } else if (wstrb && !(bus = bus_write(m, word_addr, wdata, wstrb))) {
        m->bad_addr = addr;
        return stop(m, PYRO_BUS_ERROR, "BUSERR %08x", addr, 0);
    }

    if (write && dest)
        m->r[dest] = value;
    m->pc = next;
    m->cycles++;
    return bus == 2 ? PYRO_STOPPED : PYRO_RUNNING;
}

pyro_status pyro_run(pyro_machine *m, uint64_t budget)
{
    pyro_status s = PYRO_RUNNING;
    if (!budget)
        while ((s = pyro_step(m)) == PYRO_RUNNING) {}
    else
        while (budget-- && (s = pyro_step(m)) == PYRO_RUNNING) {}
    return s;
}
