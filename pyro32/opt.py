"""Optimize symbolic Pyro instructions before branch and address relocation."""
from collections import Counter, defaultdict
import re
from isa import Program

LEVELS = ('none', 'address', 'branch', 'forward', 'allocate',
          'fold', 'strength', 'peephole', 'cse', 'coalesce', 'hoist', 'inline')
DEFAULT_OPT = LEVELS.index('coalesce')
INVERT = {'BEQ': 'BNE', 'BNE': 'BEQ'}
STORES = {'STORE', 'SB', 'SH'}
LOADS = {'LOAD', 'LB', 'LBU', 'LH', 'LHU'}


class Buffer(Program):
    """Keep the encoder interface used by the scalar and wide lowerers."""
    def emit(self, op, d=0, a=0, b=0, imm=0):
        self.words.append((op, d, a, b, imm))

    def label(self, name):
        self.emit('LABEL', imm=name)

    def jump(self, op, label, d=0, a=0):
        self.emit(op, d, a, imm=label)

    def address(self, reg, name, offset=0):
        self.emit('ADDR', reg, imm=(name, offset))

    def finish(self, out, fn, lines, scratch):
        code = addresses(self.words, out.globals)
        if out.opt >= 11:
            code = [item for ins in code for item in
                    (out.leaves.get(ins[4], [ins]) if ins[0] == 'CALL' else [ins])]
        if out.opt >= 2:
            code = branches(code)
        if out.opt >= 3:
            code = promote(code, fn, lines, scratch)
            code = eliminate(forward(code))
            if out.opt >= 5:
                code = eliminate(forward(simplify(code, out.opt)))
            if out.opt >= 4:
                code = eliminate(forward(allocate(code)))
            if out.opt >= 7:
                code = eliminate(forward(peephole(code)))
            if out.opt >= 8:
                code = eliminate(forward(common(code)))
            if out.opt >= 9:
                code = coalesce(code)
            if out.opt >= 10:
                code = hoist(code)
            code = list(lower_slots(code))
        if out.opt >= 11:
            remember_leaf(out.leaves, fn.name, code)
        for op, d, a, b, k in code:
            # wide.shift uses local labels based on the current instruction count.
            if op in ('LABEL', 'BEQ', 'BNE', 'JMP') and k.startswith('.shift'):
                k = fn.name + ':' + k
            if op == 'LABEL':
                out.label(k)
            elif op in ('CALL','JMP','BEQ','BNE'):
                out.jump(op, k, d, a)
            elif op == 'ADDR':
                out.address(d, *k)
            else:
                out.emit(op, d, a, b, k)


def addresses(code, symbols):
    """Fold known data addresses and frame offsets into memory operands."""
    result = []
    for op, d, a, b, k in code:
        if op == 'ADDR' and k[0] in symbols:
            n = symbols[k[0]] + k[1]
            if -524288 <= n < 524288:
                op, k = 'LI', n
        if (op in LOADS and d == a) or (op in STORES and a == 2 and d == 1):
            prev, dst, base, _, offset = result[-1]
            # Stores are issued with an expendable address scratch register.
            if prev in ('ADDI','LI') and dst == a and a != 6 and -524288 <= offset+k < 524288:
                result.pop()
                a, k = base, k+offset
        result.append((op, d, a, b, k))
    return result


def branches(code):
    result = []
    for ins in code:
        if ins[0] == 'LABEL' and result and result[-1][0] == 'JMP':
            target = result[-1][4]
            if target == ins[4]:
                result.pop()
            elif len(result) >= 2 and result[-2][0] in INVERT and result[-2][4] == ins[4]:
                result.pop()
                op, d, a, _, _ = result.pop()
                result.append((INVERT[op], d, a, 0, target))
        result.append(ins)
    return result


def promote(code, fn, lines, scratch):
    """Name private stack words as virtual registers. Escapes stay in RAM."""
    private = set(fn.objects)
    for line in lines:
        if ' = alloca ' in line:
            continue
        for m in re.finditer(r'%\d+', line):
            if m[0] not in private:
                continue
            if not (re.fullmatch(r'(?:%\d+ = load|store) (?:ptr|i32|float)(?: .*)?, ptr ', line[:m.start()])
                    and re.fullmatch(r', align \d+', line[m.end():])):
                private.remove(m[0])
    offsets = {fn.objects[n] for n in private}
    slots_end = 4 + 8*len(fn.slots)
    result = []
    for op, d, a, b, k in code:
        if op in ('LOAD','STORE') and a == 6 and (0 < k < slots_end or
                k in offsets or scratch <= k < fn.frame):
            v = k + 8
            d, a = (d, v) if op == 'LOAD' else (v, d)
            op, k = 'MOV', 0
        result.append((op,d,a,b,k))
    return result


def lower_slots(code):
    for op, d, a, b, k in code:
        if op == 'MOV':
            if d >= 8:
                yield 'STORE', a, 6, 0, d-8
            elif a >= 8:
                yield 'LOAD', d, 6, 0, a-8
            elif d != a:
                yield 'ADDI', d, a, 0, 0
        else:
            yield op, d, a, b, k


CALLS = {'CALL', 'CALLR'}
CUT = {'JR', 'JMP', 'BEQ', 'BNE', 'LABEL'} | CALLS
SIDE_EFFECTS = CUT | STORES | LOADS | {'SDIV', 'DIV', 'SREM', 'REM'}


def flow(ins):
    """Read and written registers, including implicit ABI operands."""
    op, d, a, b, _ = ins
    if op in CALLS:
        return {1,2,3,4,5,a} - {0}, {1,2,3,4,5,7}
    if op == 'JR':
        return {1,2,a}, set()
    if op in STORES or op in INVERT:
        return {d,a} - {0}, set()
    return {a,b} - {0}, {d} - {0}


def liveness(code):
    """Solve live-out sets over joins, switches and back edges."""
    labels = {k:i for i,(op,_,_,_,k) in enumerate(code) if op == 'LABEL'}
    info = list(map(flow, code))
    before = [set() for _ in code] + [set()]
    after = [None]*len(code)
    changed = True
    while changed:
        changed = False
        for i in reversed(range(len(code))):
            op, _, _, _, k = code[i]
            live = before[i+1] if op not in ('JMP','JR') else set()
            if op in INVERT or op == 'JMP':
                live = live | before[labels[k]]
            after[i] = live
            reads, writes = info[i]
            incoming = (live - writes) | reads
            if before[i] != incoming:
                before[i] = incoming
                changed = True
    return after


def eliminate(code):
    while True:
        kept = [ins for ins, live in zip(code, liveness(code))
                if ins[0] in SIDE_EFFECTS or ins[1] == 6 or ins[1] in live]
        if len(kept) == len(code):
            return code
        code = kept


def forward(code):
    """Track copies within a straight-line region. Keep spilled inputs legal."""
    values, roots = {}, {}
    result = []
    for i, (op,d,a,b,k) in enumerate(code):
        def source(r):
            val = values.get(r, r)
            if val == 0:
                return 0
            root = roots.get(val, val)
            if 0 < root < 8 and values.get(root, root) == val:
                return root
            if r >= 8 or r in values:
                for reg in (1,2,3,4,5,7):
                    if values.get(reg,reg) == val:
                        return reg
            return r

        a, b = source(a), source(b)
        if op in STORES or op in INVERT:
            d = source(d)
        if op == 'MOV':
            if values.get(d,d) == values.get(a,a):
                continue
            values[d] = values.get(a,a)
        elif op in CUT:
            values.clear()
        elif op not in STORES:
            values[d] = -i-1
            roots[-i-1] = d
        result.append((op,d,a,b,k))
    return result


def allocate(code):
    """Color private words against precolored machine registers. A failed
    color keeps the original stack slot, so no additional spills are needed."""
    conflicts = defaultdict(set)
    moves = defaultdict(Counter)
    for ins, live in zip(code, liveness(code)):
        op, d, a, _, _ = ins
        if op == 'MOV':
            moves[d][a] += 1
            moves[a][d] += 1
        for dst in flow(ins)[1]:
            for r in live:
                if dst != r and not (op == 'MOV' and a == r):
                    conflicts[dst].add(r)
                    conflicts[r].add(dst)
    colors = {i:i for i in range(8)}
    for v in sorted((v for v in moves if v >= 8), key=lambda v: -sum(moves[v].values())):
        used = {colors.get(r) for r in conflicts[v]}
        free = [r for r in (7,5,4,3,2,1) if r not in used]
        if free:
            colors[v] = max(free, key=lambda r: moves[v][r])
    return [(op,colors.get(d,d),colors.get(a,a),b,k) for op,d,a,b,k in code]


def signed(n):
    return (n + 0x80000000) % 0x100000000 - 0x80000000


# Only total operations. Leave division and memory faults observable.
FOLD = {
    'ADD': lambda x,y: x+y, 'SUB': lambda x,y: x-y, 'MUL': lambda x,y: x*y,
    'AND': lambda x,y: x&y, 'OR': lambda x,y: x|y, 'XOR': lambda x,y: x^y,
    'SHL': lambda x,y: x << (y&31), 'SAR': lambda x,y: x >> (y&31),
    'SHR': lambda x,y: (x & 0xffffffff) >> (y&31),
    'SLT': lambda x,y: int(x < y), 'SLTU': lambda x,y: int((x&0xffffffff) < (y&0xffffffff)),
    'MULH': lambda x,y: (x*y) >> 32,
}


def simplify(code, level):
    constants = {0:0}
    result = []
    for op,d,a,b,k in code:
        if op in CUT:
            constants = {0:0}
        elif op not in STORES:
            x, y = constants.get(a), constants.get(b)
            value = None
            if op == 'LI':
                value = k
            elif op == 'LUI':
                value = signed(k << 12)
            elif op == 'MOV':
                value = x
            elif op == 'ADDI' and x is not None:
                value = signed(x+k)
            elif op in FOLD and x is not None and y is not None:
                value = signed(FOLD[op](x,y))
            elif level >= 6:
                if op in ('ADD','MUL','AND','OR','XOR') and x is not None:
                    a,b,x,y = b,a,y,x
                if op == 'SUB' and y is not None:
                    op,y = 'ADD',-y
                    if not -524288 <= y < 524288:
                        op,y = 'SUB',-y
                if op in ('ADD','XOR','OR','SHL','SHR','SAR') and y == 0 or (
                        (op == 'MUL' and y == 1) or (op == 'AND' and y == -1)):
                    op,b = 'MOV',0
                elif op == 'ADD' and y is not None and -524288 <= y < 524288:
                    op,b,k = 'ADDI',0,y
                elif op == 'MUL' and y == 2:
                    op,b = 'ADD',a
                elif op in ('MUL','AND') and y == 0:
                    value = 0
            if value is not None and d < 8 and -524288 <= value < 524288:
                op,a,b,k = 'LI',0,0,value
            constants[d] = value
        result.append((op,d,a,b,k))
    return result


def peephole(code):
    result = []
    widths = {}
    shifted = 32
    for (op,d,a,b,k), live in zip(code, liveness(code)):
        if op in INVERT and a == 0 and d not in live and result:
            prev, dest, x, y, _ = result[-1]
            if dest == d and (prev == 'XOR' or (prev == 'SLTU' and x == 0)):
                result.pop()
                d,a = y,x
        if op == 'SHR' and d == a and len(result) >= 2:
            shift, load = result[-1], result[-2]
            if (shift == ('SHL',d,d,b,0) and load[:2] == ('LI',b)
                    and d != b and 0 < load[4] < 32 and shifted <= 32-load[4]):
                result.pop()
                widths[d] = shifted
                continue
        if op in CUT:
            widths.clear()
        elif op not in STORES:
            shifted = widths.get(a,32)
            widths[d] = {'LBU':8,'LHU':16,'SLT':1,'SLTU':1}.get(op,32)
        result.append((op,d,a,b,k))
    return result


def common(code):
    """Reuse pure expressions only while the result and operands survive."""
    result, available = [], {}
    for ins in code:
        op,d,a,b,k = ins
        if op in CUT:
            available.clear()
        elif op not in STORES:
            key = (op,a,b,k)
            if key in available:
                ins = ('MOV',d,available[key],0,0)
            available = {expr:r for expr,r in available.items()
                         if r != d and d not in expr[1:3]}
            if (op in FOLD or op in ('LI','LUI','ADDI','ADDR')) and d not in (a,b):
                available[key] = d
        result.append(ins)
    return result


def coalesce(code):
    """Write a result directly to its final register when the scratch dies."""
    result = []
    for ins, live in zip(code, liveness(code)):
        op,d,a,_,_ = ins
        if op == 'MOV' and d < 8 and a < 8 and a not in live and result:
            prev,dst,x,y,k = result[-1]
            if dst == a and prev not in CUT and prev not in STORES:
                result[-1] = (prev,d,x,y,k)
                continue
        result.append(ins)
    return result


def hoist(code):
    """Move pure expressions out of single-block, single-entry loops.
    Use only spare physical registers. Never speculate a load or a divide."""
    targets = Counter(k for op,_,_,_,k in code if op in INVERT or op == 'JMP')
    after = liveness(code)
    result = []
    changed = False
    for i, ins in enumerate(code):
        op,_,_,_,k = ins
        if op == 'LABEL':
            start = i
        if (op in INVERT and targets[k] == 1 and code[start][4] == k
                and all(t[0] not in CUT for t in code[start+1:i])):
            body = code[start+1:i]
            writes = {d for op,d,_,_,_ in body if op not in STORES}
            spare = sorted({1,2,3,4,5,7} - after[start] - writes)
            moved, rest = [], []
            for t in body:
                op,d,a,b,k = t
                if (spare and (op in FOLD or op in ('LI','LUI','ADDI','ADDR'))
                        and d != 6 and a not in writes and b not in writes):
                    reg = spare.pop()
                    moved.append((op,reg,a,b,k))
                    rest.append(('MOV',d,reg,0,0))
                else:
                    rest.append(t)
            if moved:
                changed = True
                result[-len(body)-1:] = moved + [code[start]] + forward(rest+[ins])
                continue
        result.append(ins)
    return eliminate(result) if changed else result


def remember_leaf(leaves, name, code):
    """Inline only previously defined, short, frameless straight-line bodies.
    Match and discard the complete ABI wrapper. Keep the out-of-line entry."""
    if len(code) > 16 or len(code) < 6:
        return
    frame = code[1][4]
    if (code[:3] != [('LABEL',0,0,0,name), ('ADDI',6,6,0,frame), ('STORE',7,6,0,0)]
            or code[-3:] != [('LOAD',7,6,0,0), ('ADDI',6,6,0,-frame), ('JR',0,7,0,0)]):
        return
    body = code[3:-3]
    if all(op not in CUT and 6 not in (d,a,b) for op,d,a,b,_ in body):
        leaves[name] = body
