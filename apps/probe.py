"""Check individual runtime exports independently of incidental linkage by other calls."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'sdk'))
from pyro import ROOT, RUN, DEFAULT_OPT, compile_c, save


def exports(tmp):
    probe = tmp/'export.c'
    for header in ('stdio', 'stdlib', 'string', 'ctype', 'math'):
        text = (ROOT/f'pyro32/include/{header}.h').read_text()
        names = re.findall(r'^\w+[ *]+(\w+)\(', text, re.M)
        missing = []
        for name in names:
            probe.write_text(f'#include <{header}.h>\n'
                             f'void (*volatile ref)(void) = (void (*)(void)){name};\n'
                             'int main(void) { return !ref; }\n')
            image = compile_c([probe], full=True, opt=DEFAULT_OPT)
            if image.unresolved():
                missing.append(name)
            else:
                image.link()
        print(f'{header}: {len(names)-len(missing)}/{len(names)} link')
        if missing:
            raise RuntimeError(f'{header}: missing {missing}')


def loader(tmp):
    source = tmp/'exit.c'
    source.write_text('int main(void) { return 23; }')
    path = tmp/'exit.hex'
    compile_c([source], full=True, opt=DEFAULT_OPT).save(path)

    def check(status, message):
        result = subprocess.run([RUN, '--max-cycles', '10000', path], text=True,
                                capture_output=True, timeout=10)
        if result.returncode != status or message not in result.stderr:
            raise RuntimeError(result.stderr)

    check(23, 'halted with status 23')
    data = path.with_suffix('.data.hex')
    data.rename(tmp/'absent')
    check(2, 'into RAM')
    path.write_text('invalid-word\n')
    check(2, 'into the 4096 KiB ROM')
    print('loader: map optional, exit 23, missing data and malformed ROM rejected')


def resize(tmp):
    # A three-byte block has thirteen bytes of allocator padding. Only the
    # requested bytes should need initialization before growing it.
    source = tmp/'resize.c'
    source.write_text('''#include <stdlib.h>
int main(void) {
    char *p = malloc(3);
    if (!p) return 1;
    p[0] = 'o'; p[1] = 'k'; p[2] = 0;
    char *q = realloc(p, 64);
    if (!q || q[0] != 'o' || q[1] != 'k' || q[2]) return 2;
    free(q);
    return 0;
}
''')
    path = tmp/'resize.hex'
    save(compile_c([source], full=True, opt=DEFAULT_OPT), path)
    for flags in ([], ['--strict-uninit']):
        result = subprocess.run([RUN, '--debug', '--max-cycles', '1000000', *flags, path],
                                text=True, capture_output=True, timeout=10)
        print('realloc 3 -> 64', *flags, result.stderr.strip())
        if result.returncode or 'halted with status 0' not in result.stderr or 'never-written' in result.stderr:
            raise RuntimeError('unexpected resize probe result')


if __name__ == '__main__':
    subprocess.run(['make','-s','-C',ROOT/'emu','pyro32-run'], check=True)
    with TemporaryDirectory() as tmp:
        exports(Path(tmp))
        loader(Path(tmp))
        resize(Path(tmp))
