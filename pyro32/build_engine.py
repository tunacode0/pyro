"""Link the unmodified engine, Pyro runtime and guest MMIO adapter."""
import argparse
from pathlib import Path
from cc import compile_c, HERE, MAP
from survey import sources, DOOM


MEMORY = {'byte': (), 'copy': ('memcpy',), 'set': ('memset',), 'word': ('memcpy','memset')}


def build(out, memory='word'):
    units = sources()
    p = compile_c([*units, HERE/'guest.c'], [DOOM], full=True, words=MEMORY[memory])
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
    parser.add_argument('--memory', choices=MEMORY, default='word')
    args = parser.parse_args()
    build(args.o, args.memory)
