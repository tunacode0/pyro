"""Pyro-32 encoder and two-pass label resolver. Addresses in labels are word indices."""
OPS = """LI ADD SUB MUL DIV AND OR XOR JMP BEQ BNE LOAD STORE ADDI LUI
SHL SHR SAR SLT SLTU SDIV REM SREM LB LBU LH LHU SB SH CALL JR HALT MULH CALLR""".split()


def encode(op, d=0, a=0, b=0, imm=0):
    if not all(0 <= r < 8 for r in (d, a, b)):
        raise ValueError("invalid register")
    if not -(1 << 19) <= imm < (1 << 19) or (b and imm):
        raise ValueError(f"bad immediate {imm} for {op}")
    return OPS.index(op) << 26 | d << 23 | a << 20 | b << 17 | (imm & 0xfffff)


class Program:
    def __init__(self):
        self.words = []
        self.labels = {}
        self.refs = {}
        self.data = bytearray(256)  # leave null unmapped by the linker
        self.globals = {}
        self.pointers = {}
        self.addresses = {}
        self.units = 0

    def label(self, name):
        if name in self.labels or name in self.globals:
            raise ValueError(f"duplicate label {name}")
        self.labels[name] = len(self.words)

    def emit(self, *args, **kwargs):
        self.words.append(encode(*args, **kwargs))

    def const(self, reg, n):
        if not -(1 << 31) <= n < (1 << 32):
            raise ValueError(n)
        if -(1 << 19) <= n < (1 << 19):
            self.emit("LI", reg, imm=n)
        else:
            high = ((n >> 12) + 0x80000) % 0x100000 - 0x80000
            self.emit("LUI", reg, imm=high)
            self.emit("ADDI", reg, reg, imm=n & 4095)

    def jump(self, op, label, d=0, a=0):
        self.refs[len(self.words)] = op, label, d, a
        self.words.append(0)

    def address(self, reg, name, offset=0):
        self.addresses[len(self.words)] = reg, name, offset
        self.words.extend([0, 0])

    def unresolved(self):
        symbols = dict(self.globals)
        symbols.update((name, 4*i) for name, i in self.labels.items())
        missing = ({name for _,name,_ in self.addresses.values()} |
                   {name for name,_ in self.pointers.values()}) - symbols.keys()
        missing.update(name for _,name,_,_ in self.refs.values() if name not in self.labels)
        return missing

    def link(self):
        missing = self.unresolved()
        symbols = dict(self.globals)
        symbols.update((name, 4*i) for name, i in self.labels.items())
        if missing:
            raise ValueError('undefined symbols: '+', '.join(sorted(missing)))
        for pos, (name, off) in self.pointers.items():
            self.data[pos:pos+4] = ((symbols[name]+off) & 0xffffffff).to_bytes(4,'little')
        for i, (reg, name, off) in self.addresses.items():
            n = (symbols[name]+off) & 0xffffffff
            self.words[i] = encode('LUI', reg, imm=((n >> 12)+0x80000)%0x100000-0x80000)
            self.words[i+1] = encode('ADDI', reg, reg, imm=n & 4095)
        for i, (op, name, d, a) in self.refs.items():
            target = self.labels[name]
            if op in ("BEQ", "BNE"):
                self.words[i] = encode(op, d, a, imm=target-i-1)
            elif op in ("CALL", "JMP") and target < 1 << 26:
                self.words[i] = encode(op) | target
            else:
                raise ValueError((op, name))

    def save(self, path):
        self.link()
        data = self.data + bytes(-len(self.data)%4)
        path.with_suffix('.data.hex').write_bytes(''.join(
            data[i:i+4][::-1].hex()+'\n' for i in range(0,len(data),4)).encode('ascii'))
        path.write_bytes("".join(f"{w:08x}\n" for w in self.words).encode("ascii"))
