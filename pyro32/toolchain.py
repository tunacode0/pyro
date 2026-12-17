"""Locate host tools without shell wrappers."""
import os
from pathlib import Path
from shutil import which


def tool(name, variable=None):
    override = os.environ.get(variable) if variable else None
    if override:
        found = which(override)
        if found:
            return found
        raise ValueError(f'{variable} points to a missing or non-executable tool: {override}')
    found = which(name)
    if found:
        return found
    hint = f' or set {variable} to its executable path' if variable else ''
    raise ValueError(f'Cannot find {name}. Add it to PATH{hint}.')


def clang():
    return tool('clang', 'PYRO_CLANG')


def source_prefix(path):
    """Make __FILE__ independent of the checkout and external source folder."""
    root = Path(__file__).resolve().parents[1]
    path = Path(path).resolve()
    prefix = root if root in path.parents else path.parent
    return '-fmacro-prefix-map='+str(prefix)+'=.'
