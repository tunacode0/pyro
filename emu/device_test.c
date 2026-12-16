/* Checks the integration points that the RTL comparison cannot reach yet:
 * memory-mapped device access, resumable pyro_run budgets, and uninitialized
 * RAM detection. */
#include "pyro32.h"

#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "device_test:%d: %s\n", __LINE__, #c); failures++; } } while (0)

static uint32_t enc(unsigned op, unsigned d, unsigned a, unsigned b, int32_t imm)
{
    return op << 26 | d << 23 | a << 20 | b << 17 | ((uint32_t)imm & 0xfffff);
}

typedef struct { uint32_t word[4]; int reads, writes; unsigned last_wstrb; } regs;

static uint32_t dev_read(pyro_machine *m, void *ctx, uint32_t off)
{
    (void)m;
    regs *r = ctx;
    r->reads++;
    return r->word[off / 4];
}

static void dev_write(pyro_machine *m, void *ctx, uint32_t off, uint32_t wdata, unsigned wstrb)
{
    (void)m;
    regs *r = ctx;
    uint32_t mask = 0;
    for (int i = 0; i < 4; i++)
        if (wstrb >> i & 1)
            mask |= 0xffu << 8 * i;
    r->word[off / 4] = (r->word[off / 4] & ~mask) | (wdata & mask);
    r->writes++;
    r->last_wstrb = wstrb;
}

static void load(pyro_machine *m, const uint32_t *code, uint32_t n)
{
    free(m->code);
    m->code = malloc(n * sizeof *code);
    memcpy(m->code, code, n * sizeof *code);
    m->code_words = n;
    pyro_reset(m);
}

int main(void)
{
    pyro_machine m;
    CHECK(pyro_init(&m, 4096) == 0);
    regs r = {{0x11228344, 0, 0, 0}, 0, 0, 0};
    pyro_device d = {"test", 0xf0000000u, 16, &r, dev_read, dev_write};
    CHECK(pyro_map(&m, &d) == 0);
    CHECK(pyro_map(&m, &d) != 0);                      /* overlaps itself */
    pyro_device low = {"low", 0, 16, &r, dev_read, dev_write};
    CHECK(pyro_map(&m, &low) != 0);                    /* overlaps RAM */

    const uint32_t mmio[] = {
        enc(OP_LUI, 1, 0, 0, 0xf0000),                 /* R1 = 0xf0000000 */
        enc(OP_LB, 2, 1, 0, 1),                        /* byte 1 of word 0: 0x83 */
        enc(OP_SB, 2, 1, 0, 6),                        /* word 1 lane 2 */
        enc(OP_LHU, 3, 1, 0, 6),
        enc(OP_STORE, 3, 1, 0, 12),
        enc(OP_LOAD, 4, 1, 0, 16),                     /* past the device: bus error */
    };
    load(&m, mmio, 6);
    CHECK(pyro_run(&m, 0) == PYRO_BUS_ERROR);
    CHECK(m.r[2] == 0xffffff83);
    CHECK(r.word[1] == 0x00830000);                   /* SB: wstrb 0100, wdata Rd << 16 */
    CHECK(m.r[3] == 0x0083);
    CHECK(r.word[3] == 0x0083 && r.last_wstrb == 15 && r.writes == 2 && r.reads == 2);
    CHECK(m.bad_addr == 0xf0000010 && m.pc == 20 && m.cycles == 5);

    /* A resumable budget gives the same machine state as one unlimited run. */
    const uint32_t loop[] = {
        enc(OP_LI, 1, 0, 0, 1000),
        enc(OP_ADDI, 2, 2, 0, 3),
        enc(OP_ADDI, 1, 1, 0, -1),
        enc(OP_BNE, 1, 0, 0, -3),
        enc(OP_HALT, 2, 0, 0, 0),
    };
    load(&m, loop, 5);
    pyro_status s;
    int chunks = 0;
    while ((s = pyro_run(&m, 7)) == PYRO_RUNNING)
        chunks++;
    CHECK(s == PYRO_HALTED && m.result == 3000 && m.cycles == 3001 && chunks == 428);

    /* Loads of never-written RAM: counted, or a stop in strict mode. */
    const uint32_t uninit[] = {
        enc(OP_LI, 1, 0, 0, 0x100),
        enc(OP_LI, 3, 0, 0, 0x5a),
        enc(OP_SB, 3, 1, 0, 0),
        enc(OP_LBU, 2, 1, 0, 0),                       /* written byte: fine */
        enc(OP_LHU, 2, 1, 0, 0),                       /* byte 0x101 never written */
        enc(OP_HALT, 2, 0, 0, 0),
    };
    load(&m, uninit, 6);
    CHECK(pyro_run(&m, 0) == PYRO_HALTED && m.uninit_reads == 1);
    CHECK(m.uninit_pc == 16 && m.uninit_addr == 0x100);
    memset(m.ram_init, 0, m.ram_size);
    m.strict_uninit = 1;
    load(&m, uninit, 6);
    CHECK(pyro_run(&m, 0) == PYRO_UNINIT && m.pc == 16 && m.r[2] == 0x5a);

    pyro_free(&m);
    if (failures)
        return 1;
    puts("device_test: ok");
    return 0;
}
