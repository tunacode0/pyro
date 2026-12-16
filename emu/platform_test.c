// Test-only bus fixture. No host file access, display or wall-clock dependency.
#include "pyro32.h"
#include "../pyro32/include/pyro_platform.h"
#include <assert.h>
#include <string.h>

static unsigned path, handle, pos, buffer, count, ticks=100, events, commands;
static unsigned result, presented, titled, sent;
static int engine, wad_request;
static char content[3];

static uint32_t read_reg(pyro_machine *m, void *ctx, uint32_t off) {
    (void)m; (void)ctx;
    switch (off) {
        case PYRO_TICKS: return ticks;
        case PYRO_KEY: return events++ ? 0 : 0x80000109;
        case PYRO_RESULT: return result;
        default: assert(0); return 0;
    }
}

static void write_reg(pyro_machine *m, void *ctx, uint32_t off, uint32_t v, unsigned strobes) {
    (void)ctx;
    assert(strobes == 15);
    switch (off) {
        case PYRO_TX:
            if (!engine) { assert(sent < 2 && v == (unsigned)"OK"[sent]); }
            ++sent; return;
        case PYRO_SLEEP: ticks += v; return;
        case PYRO_TITLE: assert(v < m->ram_size); titled++; return;
        case PYRO_PRESENT: assert(v == PYRO_FB_BASE); presented++; return;
        case PYRO_PATH: path=v; return;
        case PYRO_HANDLE: handle=v; return;
        case PYRO_OFFSET: pos=v; return;
        case PYRO_BUFFER: buffer=v; return;
        case PYRO_COUNT: count=v; return;
        case PYRO_CMD: break;
        default: assert(0);
    }
    assert(v > 0 && v <= PYRO_MKDIR);
    commands |= 1u << v;
    result = 0;
    if (engine) {
        assert(path && path < PYRO_HEAP_END && m->ram_init[path]);
        if (v == PYRO_OPEN_R && path <= m->ram_size-10 &&
            !memcmp(m->ram+path, "doom1.wad", 10)) wad_request = 1;
        result = v == PYRO_MKDIR ? 0 : (unsigned)-2;
        return;
    }
    switch (v) {
        case PYRO_OPEN_R: case PYRO_OPEN_W:
            assert(path < m->ram_size-6 && !memcmp(m->ram+path,"probe",6));
            result=7; break;
        case PYRO_SIZE: assert(handle==7); result=3; break;
        case PYRO_WRITE:
            assert(handle==7 && !pos && count==3 && buffer<=m->ram_size-count);
            memcpy(content,m->ram+buffer,3); result=3; break;
        case PYRO_READ:
            assert(handle==7 && pos==1 && count==4 && buffer<=m->ram_size-count);
            memcpy(m->ram+buffer,content+1,2);
            memset(m->ram_init+buffer,1,2); result=2; break;
        case PYRO_CLOSE: assert(handle==7); break;
    }
}

int main(int argc, char **argv) {
    assert(argc==4);
    engine = !strcmp(argv[3],"engine");
    pyro_machine m;
    assert(!pyro_init(&m,PYRO_RAM_SIZE));
    assert(!pyro_load_hex(&m,argv[1],0,0));
    assert(!pyro_load_hex(&m,argv[2],1,0));
    m.strict_uninit=1;
    pyro_device bus={"test",PYRO_MMIO,4096,NULL,read_reg,write_reg};
    assert(!pyro_map(&m,&bus));
    pyro_status status = PYRO_RUNNING;
    while (status==PYRO_RUNNING && m.cycles < 10000000 && !wad_request) {
        status = pyro_step(&m);
        if (m.cycles >= 2) assert(m.r[6]>=PYRO_HEAP_END && m.r[6]<=PYRO_STACK_TOP);
    }
    printf("%s status=%d pc=%08x cycles=%llu result=%u commands=%x addr=%08x\n",
           argv[3],status,m.pc,(unsigned long long)m.cycles,m.result,commands,m.bad_addr);
    fflush(stdout);
    if (engine) {
        assert(status==PYRO_RUNNING && wad_request && sent);
    } else {
        assert(status==PYRO_HALTED && m.result==42 && commands==0x3fe);
        assert(presented==1 && titled==1 && sent==2 && events==2);
    }
    pyro_free(&m);
}
