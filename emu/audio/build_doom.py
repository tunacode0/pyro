"""Link the engine with native sound effects and music: pyro32/build_engine.py's engine and
adapter, FEATURE_SOUND, and the Pyro mixer in emu/audio/guest."""
import argparse
import sys
from pathlib import Path

AUDIO = Path(__file__).resolve().parent
sys.path.insert(0, str(AUDIO.parents[1]/'pyro32'))
from build_engine import DOOM, MEMORY, VIDEO, emit_expand, sources  # noqa: E402
from cc import MAP, compile_c  # noqa: E402
from opt import DEFAULT_OPT, LEVELS  # noqa: E402

GUEST = AUDIO/'guest'


def build(out, opt=DEFAULT_OPT, music=True, sfx=True):
    """music/sfx False build with -nomusic/-nosfx (benchmarks and tests)."""
    units = sources()
    p = compile_c([*units, GUEST/'adapter.c', GUEST/'doom_sound.c', GUEST/'opl_music.c', GUEST/'pcm.c'],
                  [DOOM, GUEST/'include'], full=True, words=MEMORY['word'],
                  defines=VIDEO['indexed'] + ('FEATURE_SOUND',) +
                  (() if music else ('PYRO_NOMUSIC',)) + (() if sfx else ('PYRO_NOSFX',)), opt=opt)
    emit_expand(p)
    if len(p.words)*4 > MAP['ROM_SIZE']:
        raise ValueError('image exceeds ROM')
    p.link()
    out.parent.mkdir(parents=True, exist_ok=True)
    p.save(out)
    symbols = [('code', i*4, k) for k, i in p.labels.items() if ':' not in k and not k.startswith('.')]
    symbols += [('data', i, k) for k, i in p.globals.items()]
    out.with_suffix('.map').write_text(''.join(f'{t} {a:08x} {n}\n' for t, a, n in sorted(symbols)))
    print(f'{len(units)} units + guest + audio linked: {len(p.words)*4} code bytes, '
          f'{len(p.data)} data bytes, {len(p.unresolved())} unresolved')
    return p


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('-o', type=Path, default=AUDIO.parents[1]/'build/doom-audio.hex')
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
    parser.add_argument('--no-music', action='store_true', help='pass -nomusic to the engine')
    parser.add_argument('--no-sfx', action='store_true', help='pass -nosfx to the engine')
    args = parser.parse_args()
    build(args.o, args.O, not args.no_music, not args.no_sfx)
