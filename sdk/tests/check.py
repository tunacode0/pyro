"""Differential tests of the SDK against the local C library and libm."""
import math
from pathlib import Path
import random
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from pyro import ROOT, RUN, build, DEFAULT_OPT


def guest(source, level, env=()):
    path = build(source, level, tmp/'test.hex', env)[0]
    r = subprocess.run([RUN, '--debug', '--strict-uninit', '--max-cycles', '2000000000',
                        '--data-dir',tmp,path], capture_output=True, text=True, timeout=90)
    if f'halted with status {r.returncode} ' not in r.stderr:
        raise RuntimeError(r.stderr)
    return r


def host(src):
    exe = tmp/'host'
    subprocess.run(['clang','-std=c11','-D_DARWIN_C_SOURCE','-DHOST','-O1',src,'-o',exe],check=True)
    return subprocess.run([exe], cwd=tmp, capture_output=True, text=True,
                          env={'SDK_TEST':'A=B "test"', 'SDK_EMPTY':''})


def libc():
    src = HERE/'libc.c'
    h = host(src)
    assert h.returncode == 0
    for level in (0, DEFAULT_OPT):
        g = guest(src,level,['SDK_TEST=A=B "test"', 'SDK_EMPTY='])
        assert g.returncode == 0 and g.stdout == h.stdout, (h.stdout, g.stdout, g.stderr)
        limits = guest(HERE/'limits.c', level)
        assert limits.returncode == 0, limits.stderr
    for flags in ('', '#define TEST_ASSERT', '#define TEST_ASSERT\n#define NDEBUG'):
        src = tmp/'fatal.c'
        src.write_text(flags+'\n'+(HERE/'fatal.c').read_text())
        h = host(src)
        for level in (0, DEFAULT_OPT):
            g = guest(src,level)
            assert g.returncode == h.returncode == (7 if 'NDEBUG' in flags else 134), (g,h)
            if g.returncode == 134:
                assert 'Aborted' in g.stdout and ('Assertion failed' in g.stdout) == bool(flags)
    print('libc, environment, errors, abort and assertions matched host at O0/O9', flush=True)


def bits(x):
    return struct.unpack('>Q',struct.pack('>d',x))[0]


def real(u):
    return struct.unpack('>d',struct.pack('>Q',u))[0]


def trig():
    rng = random.Random(456)
    values = [0., -0., math.inf, -math.inf, math.nan, 5e-324, -1e-25, 2.0**-26, 1., -1.,
              math.pi/2, math.pi, -math.pi, 1e30, 1e200, sys.float_info.max]
    values += [real(rng.getrandbits(64)) for _ in range(96)]
    values += [rng.uniform(-50,50) for _ in range(96)]
    src = tmp/'trig.c'
    src.write_text('''#include <math.h>
#include <stdio.h>
#include <errno.h>
typedef union { double d; unsigned long long u; } Bits;
static unsigned long long inputs[] = {''' + ','.join(hex(bits(x))+'ULL' for x in values) + '''};
static void emit(double d) {
    Bits b; b.d=d;
    printf("%08x%08x ", (unsigned)(b.u>>32), (unsigned)b.u);
}
int main(void) {
    for (unsigned i=0; i<sizeof inputs/sizeof inputs[0]; ++i) {
        Bits b; b.u=inputs[i];
        errno=0;
        double s=sin(b.d);
        int domain=errno == EDOM;
        emit(s); emit(atan(b.d)); printf("%d\\n",domain);
    }
    return 0;
}''')
    for level in (0,DEFAULT_OPT):
        result = guest(src,level)
        lines = result.stdout.splitlines()
        assert result.returncode == 0 and len(lines) == len(values), result.stderr
        largest = 0
        for line,x in zip(lines,values):
            sine,angle,domain = line.split()
            assert int(domain) == math.isinf(x)
            for encoded, ref in ((sine, math.nan if math.isinf(x) else math.sin(x)), (angle, math.atan(x))):
                actual = real(int(encoded,16))
                if math.isnan(ref):
                    assert math.isnan(actual)
                elif ref == 0 or abs(x) < 2**-26:
                    assert bits(actual) == bits(ref)
                else:
                    assert abs(actual-ref) <= 1e-15, (x, actual, ref)
                    largest = max(largest,abs(actual-ref))
        print(f'O{level}: sin/atan {len(values)} inputs, max absolute error {largest:.3g}')


with TemporaryDirectory() as directory:
    tmp = Path(directory)
    subprocess.run(['make','-s','-C',ROOT/'emu','pyro32-run'],check=True)
    libc()
    trig()
