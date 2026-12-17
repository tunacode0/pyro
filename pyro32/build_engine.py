"""Link the unmodified engine, Pyro runtime and guest MMIO adapter."""
import argparse
import re
from pathlib import Path
from cc import compile_c, HERE, MAP
from opt import LEVELS, DEFAULT_OPT

DOOM = HERE.parent/'external/doomgeneric/doomgeneric'


def sources():
    make = (DOOM/'Makefile').read_text().replace('\\\n', ' ')
    objects = re.search(r'^SRC_DOOM\s*=\s*(.*)$', make, re.M)[1].split()
    return [DOOM/Path(obj).with_suffix('.c') for obj in objects if obj != 'doomgeneric_xlib.o']


MEMORY = {'byte': (), 'copy': ('memcpy',), 'set': ('memset',), 'word': ('memcpy','memset')}
VIDEO = {'640': (), '320': ('DOOMGENERIC_RESX=320','DOOMGENERIC_RESY=200')}
VIDEO['indexed'] = VIDEO['320'] + ('CMAP256',)


def emit_expand(p):
    # Guest ABI: R1 points to 64000 indices, R2 to 256 packed B,G,R,0 words.
    # Walk backwards so each output word overwrites only already consumed indices.
    p.label('pyro_expand')
    e = p.emit
    e('ADDI', 3, 1, imm=320*200*4)
    e('ADDI', 4, 1, imm=320*200)
    # Process eight pixels per branch. Use R5 for the byte offset into the palette.
    p.label('pyro_expand:loop')
    for i in range(1,9):
        e('LBU', 5, 4, imm=-i)
        e('ADD', 5, 5, 5)
        e('ADD', 5, 5, 5)
        e('ADD', 5, 2, 5)
        e('LOAD', 5, 5)
        e('STORE', 5, 3, imm=-4*i)
    e('ADDI', 4, 4, imm=-8)
    e('ADDI', 3, 3, imm=-32)
    p.jump('BNE', 'pyro_expand:loop', 4, 1)
    e('JR', a=7)


def compile_engine(units, memory='word', video='indexed', opt=DEFAULT_OPT):
    p = compile_c([*units, HERE/'guest.c'], [DOOM], full=True, words=MEMORY[memory], defines=VIDEO[video], opt=opt)
    if video == 'indexed':
        emit_expand(p)
    if len(p.words)*4 > MAP['ROM_SIZE']:
        raise ValueError('image exceeds ROM')
    return p


def build(out, memory='word', video='indexed', opt=DEFAULT_OPT):
    units = sources()
    p = compile_engine(units, memory, video, opt)
    p.link()
    if not (len(p.data) <= MAP['HEAP_BASE'] < MAP['HEAP_END'] <
            MAP['STACK_TOP'] == MAP['FB_BASE'] <= MAP['RAM_SIZE']-640*400*4):
        raise ValueError('platform regions overlap')
    out.parent.mkdir(parents=True, exist_ok=True)
    p.save(out)
    symbols = [('code', i*4, key) for key,i in p.labels.items() if ':' not in key and not key.startswith('.')]
    symbols += [('data', i, key) for key,i in p.globals.items()]
    out.with_suffix('.map').write_text(''.join(
        f'{kind} {addr:08x} {name}\n' for kind,addr,name in sorted(symbols)))
    print(f'{len(units)} units + guest linked: {len(p.words)*4} code bytes, '
          f'{len(p.data)} data bytes, {len(p.unresolved())} unresolved')
    return p


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('-o',type=Path,default=HERE.parent/'build/doom.hex')
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
    parser.add_argument('--memory', choices=MEMORY, default='word')
    parser.add_argument('--video', choices=VIDEO, default='indexed')
    args = parser.parse_args()
    build(args.o, args.memory, args.video, args.O)
