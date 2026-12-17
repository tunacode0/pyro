"""Compare generated C programs with a native Clang build at both SDK levels."""
from pathlib import Path
import random
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from pyro import build, clang, DEFAULT_OPT, find_runner


def check(source, work):
    units = sorted(source.glob('*.c')) if source.is_dir() else [source]
    host = work/'host.exe'
    subprocess.run([clang(), '-std=c11', '-O0', '-ffp-contract=off', *units, '-o', host],
                   capture_output=True, check=True)
    reference = subprocess.run([host], check=True, capture_output=True, timeout=30).stdout
    for level in (0, DEFAULT_OPT):
        image = build(source, level, work/f'test-O{level}.hex')[0]
        result = subprocess.run([find_runner(), '--strict-uninit', '--debug', '--max-cycles',
                                 '2000000000', image], capture_output=True, timeout=90)
        if result.returncode or b'halted with status 0' not in result.stderr:
            raise RuntimeError(result.stderr.decode())
        if result.stdout != reference:
            n = next((i for i,(a,b) in enumerate(zip(result.stdout,reference)) if a!=b),
                     min(len(result.stdout),len(reference)))
            raise RuntimeError(f'{source.name} O{level} mismatch at byte {n}: '
                               f'{result.stdout[n:n+24]!r} != {reference[n:n+24]!r}')
        print(f'{source.name} O{level}: matches host ({len(reference)} bytes)', flush=True)


def floating(path):
    rng = random.Random(361048)
    edge32 = [0,1,0x80000000,0x80000001,0x7fffff,0x00800000,0x3f000000,0x3f800000,
              0xbf800000,0x7f7fffff,0x7f800000,0xff800000,0x7fa40000]
    edge64 = [0,1,0x8000000000000000,0x8000000000000001,0xfffffffffffff,0x10000000000000,
              0x3fe0000000000000,0x3ff0000000000000,0xbff0000000000000,0x7fefffffffffffff,
              0x7ff0000000000000,0xfff0000000000000,0x7ff2000000000000]
    def table(edges, bits):
        pairs = [(x,y) for x in edges for y in edges]
        pairs += [(rng.getrandbits(bits),rng.getrandbits(bits)) for _ in range(240)]
        return '{'+','.join(f'{{{a}ULL,{b}ULL}}' for a,b in pairs)+'}'
    path.write_text('''#include <stdio.h>
#include <stdint.h>
static const uint32_t words32[][2] = '''+table(edge32,32)+''';
static const uint64_t words64[][2] = '''+table(edge64,64)+''';
typedef union { uint32_t bits; float val; } F32;
typedef union { uint64_t bits; double val; } F64;
static void f32(float x) {
    F32 v; v.val=x;
    if ((v.bits & 0x7fffffff) > 0x7f800000) v.bits=0x7fc00000;
    fwrite(&v.bits,4,1,stdout);
}
static void f64(double x) {
    F64 v; v.val=x;
    if ((v.bits & 0x7fffffffffffffffULL) > 0x7ff0000000000000ULL)
        v.bits=0x7ff8000000000000ULL;
    fwrite(&v.bits,8,1,stdout);
}
#define CMP(a,b) putchar(((a)==(b))*1 + ((a)!=(b))*2 + ((a)<(b))*4 + \\
                        ((a)<=(b))*8 + ((a)>(b))*16 + ((a)>=(b))*32)
int main(void) {
    for (unsigned i=0;i<sizeof words32/sizeof *words32;++i) {
        F32 a,b; a.bits=words32[i][0]; b.bits=words32[i][1];
        f32(a.val+b.val); f32(a.val-b.val); f32(a.val*b.val); f32(a.val/b.val);
        f32(-a.val);
        CMP(a.val,b.val);
        putchar(__builtin_isunordered(a.val,b.val) | (__builtin_islessgreater(a.val,b.val)<<1));
    }
    for (unsigned i=0;i<sizeof words64/sizeof *words64;++i) {
        F64 a,b; a.bits=words64[i][0]; b.bits=words64[i][1];
        f64(a.val+b.val); f64(a.val-b.val); f64(a.val*b.val); f64(a.val/b.val);
        f64(-a.val);
        CMP(a.val,b.val);
        putchar(__builtin_isunordered(a.val,b.val) | (__builtin_islessgreater(a.val,b.val)<<1));
    }
    for (int offset=-48;offset<=48;++offset) {
        unsigned high=0xffffffffu-(unsigned)(offset+48);
        int signed_value = offset * 23591;
        f64((double)high); f32((float)high);
        f64((double)signed_value);
        double pos = high-0.75, neg = signed_value-0.5;
        uint32_t integers[] = { (unsigned)pos, (unsigned)(int)neg,
                                (unsigned)(float)2147483648.0 };
        fwrite(integers,sizeof integers,1,stdout);
    }
    return 0;
}
''', encoding='utf-8')


if __name__ == '__main__':
    with TemporaryDirectory() as tmp:
        work = Path(tmp)
        check(HERE/'format.c', work)
        check(HERE/'aggregate', work)
        check(HERE.parent/'examples/search', work)
        source = work/'floating.c'
        floating(source)
        check(source, work)
