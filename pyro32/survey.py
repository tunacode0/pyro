"""Compile each upstream engine unit independently. Then check combined link readiness."""
from collections import defaultdict
from pathlib import Path
import subprocess
import re
from cc import compile_c, compile_units, HERE
from isa import Program

DOOM = HERE.parent/'external/doomgeneric/doomgeneric'


def sources():
    make = (DOOM/'Makefile').read_text().replace('\\\n', ' ')
    objects = re.search(r'^SRC_DOOM\s*=\s*(.*)$', make, re.M)[1].split()
    return [DOOM/Path(obj).with_suffix('.c') for obj in objects if obj != 'doomgeneric_xlib.o']


def survey():
    units = sources()
    groups = defaultdict(list)
    for path in units:
        try:
            compile_units(Program(), [path], [])
            reason = 'compiled'
        except subprocess.CalledProcessError as exc:
            reason = next(s.split('error: ', 1)[1] for s in exc.stderr.splitlines() if 'error: ' in s)
        except (ValueError, KeyError) as exc:
            reason = str(exc).split('unsupported IR: ')[-1].split(': @')[0]
            reason = re.sub(r'^%\d+ = ', '', reason)[:70]
        groups[reason].append(path.stem)
    print(f"{len(groups['compiled'])}/{len(units)} compiled independently (no link or execution)")
    for reason, names in sorted(groups.items(), key=lambda x: -len(x[1])):
        if reason != 'compiled':
            print(len(names), reason, '|', ' '.join(names))
    if len(groups['compiled']) != len(units):
        raise SystemExit(1)
    image = compile_c(units, full=True)
    print(f'Combined code {4*len(image.words)} bytes, data {len(image.data)} bytes')
    missing = image.unresolved()
    if missing:
        print(f'Link blocked by {len(missing)} symbols:', ' '.join(sorted(missing)))
        if any(':' in name or name.startswith('unit') for name in missing):
            raise SystemExit('unresolved internal labels')
    else:
        image.link()
        print('Linked, execution unverified')


if __name__ == '__main__':
    survey()
