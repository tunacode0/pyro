"""ILP32 LLVM storage layout, global initializers and indexed addressing."""
from dataclasses import dataclass
import re
import struct


def fpbits(value, size):
    # LLVM hex literals use the double representation even for float.
    if value.startswith('0x'):
        number, = struct.unpack('>d', bytes.fromhex(value[2:]))
    else:
        number = float(value)
    return struct.pack('<f' if size == 4 else '<d', number)


def align(n, a):
    return (n+a-1) & -a


def split(text):
    """Split top-level LLVM operands, preserving nested aggregates and strings."""
    start = depth = 0
    for m in re.finditer(r'"[^"]*"|[][{}(),]', text):
        token = m[0]
        if token in '[{(':
            depth += 1
        elif token in ']})':
            depth -= 1
        elif token == ',' and depth == 0:
            yield text[start:m.start()].strip()
            start = m.end()
    if text[start:].strip():
        yield text[start:].strip()


@dataclass
class Type:
    size: int
    alignment: int
    element: object = None
    fields: tuple = ()


class Layout:
    def __init__(self, ir):
        self.defs = dict(re.findall(r'^(%[\w.]+) = type (.+)$', ir, re.M))
        self.types = {k: Type(n, n) for k, n in
                      [('i8',1), ('i16',2), ('i32',4), ('i64',8), ('ptr',4),
                       ('float',4), ('double',8)]}

    def lookup(self, name):
        if name in self.types:
            return self.types[name]
        spec = self.defs.get(name, name)
        if m := re.fullmatch(r'\[(\d+) x (.+)\]', spec):
            elem = self.lookup(m[2])
            t = Type(int(m[1])*elem.size, elem.alignment, elem)
        elif spec.startswith(('{','<{')):
            packed = spec.startswith('<')
            size, alignment, fields = 0, 1, []
            for member in split(spec.strip('<>')[1:-1]):
                field = self.lookup(member)
                a = 1 if packed else field.alignment
                alignment = max(alignment, a)
                size = align(size, a)
                fields.append((size, field))
                size += field.size
            t = Type(align(size, alignment), alignment, fields=tuple(fields))
        else:
            raise ValueError(f'unsupported type: {spec}')
        self.types[name] = t
        return t

    def indexed(self, expr):
        typ, base, *indices = split(expr)
        t = Type(0, 1, self.lookup(typ))
        offset, terms = 0, []
        for index in indices:
            kind, val = index.split()
            if kind != 'i32' and not (kind == 'i64' and val.lstrip('-').isdigit()):
                raise ValueError(index)
            if t.element:
                t = t.element
                if val.startswith('%'):
                    terms.append((val, t.size))
                else:
                    offset += int(val)*t.size
            else:
                off, t = t.fields[int(val)]
                offset += off
        base = base.removeprefix('ptr ')
        if base.startswith('getelementptr '):
            base, inner, indices = self.indexed(base[base.index('(')+1:-1])
            offset += inner
            terms.extend(indices)
        return base, offset, terms

    def define(self, p, line):
        if ' = external ' in line or line.startswith('@__main_void = hidden alias '):
            return
        m = re.fullmatch(r'@([\w.]+) = .*?\b(?:constant|global) (.*), align (\d+)(?:, .*)?', line)
        if not m:
            raise ValueError('global declaration: '+line[:65])
        name, value, alignment = m.groups()
        typ, init = self.typed(value)
        start = align(len(p.data), int(alignment))
        if name in p.globals or name in p.labels:
            raise ValueError(f'duplicate definition: {name}')
        p.globals[name] = start
        p.data.extend(bytes(start+typ.size-len(p.data)))
        self.initialize(p, start, typ, init)

    def typed(self, text):
        depth = 0
        for i, c in enumerate(text):
            if c in '[{<':
                depth += 1
            elif c in ']}>':
                depth -= 1
            elif c == ' ' and not depth:
                return self.lookup(text[:i]), text[i+1:]
        raise ValueError('invalid initializer: '+text[:60])

    def initialize(self, p, pos, typ, value):
        if value in ('zeroinitializer', 'null', 'undef'):
            return
        if value.startswith('c"'):
            data = bytes(int(h, 16) if h else ord(c)
                         for h,c in re.findall(r'\\([0-9A-Fa-f]{2})|\\?(.)', value[2:-1]))
        elif value.startswith(('[','{','<{')):
            entries = list(split(value.strip('<>')[1:-1]))
            if typ.element:
                fields = [(i*typ.element.size, typ.element) for i in range(len(entries))]
                if len(entries)*typ.element.size != typ.size:
                    raise ValueError('array length mismatch')
            else:
                fields = typ.fields
            if len(fields) != len(entries):
                raise ValueError('struct length mismatch')
            for (off, field), entry in zip(fields, entries):
                actual, init = self.typed(entry)
                if actual.size != field.size:
                    raise ValueError('initializer size mismatch')
                self.initialize(p, pos+off, field, init)
            return
        elif value.startswith('@') and typ.size == 4:
            p.pointers[pos] = (value[1:], 0)
            return
        elif value.startswith('getelementptr ') and typ.size == 4:
            base, off, terms = self.indexed(value[value.index('(')+1:-1])
            if terms or not base.startswith('@'):
                raise ValueError(value)
            p.pointers[pos] = (base[1:], off)
            return
        elif re.fullmatch(r'-?\d+\.\d+(?:e[+-]\d+)?|0x[0-9A-F]+', value):
            data = fpbits(value, typ.size)
        elif re.fullmatch(r'-?\d+', value):
            data = (int(value) % (1 << (8*typ.size))).to_bytes(typ.size, 'little')
        else:
            raise ValueError('unsupported initializer: '+value[:60])
        if len(data) != typ.size:
            raise ValueError('initializer size mismatch')
        p.data[pos:pos+typ.size] = data
