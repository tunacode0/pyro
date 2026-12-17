"""Compile each upstream engine unit independently. Then check combined link readiness."""
from collections import defaultdict
import subprocess
import re
from cc import compile_units
from build_engine import compile_engine, sources, VIDEO
from isa import Program


def survey():
    units = sources()
    groups = defaultdict(list)
    for path in units:
        try:
            compile_units(Program(), [path], [], VIDEO['indexed'])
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
    image = compile_engine(units)
    print(f'Combined code {4*len(image.words)} bytes, data {len(image.data)} bytes')
    missing = image.unresolved()
    if missing:
        print(f'Link blocked by {len(missing)} symbols:', ' '.join(sorted(missing)))
        raise SystemExit(1)
    else:
        image.link()
        print('Linked with guest adapter, 0 unresolved. Run full_test.py for execution checks.')


if __name__ == '__main__':
    survey()
