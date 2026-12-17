#!/bin/bash
# Self-checking Pyro-16 regression (archival addition, 2026-12-17).
#
#   archive/pyro16/scripts/check.sh          run every check
#   PYRO16_RECORD=1 scripts/check.sh         rewrite tests/golden (review the diff!)
#
# 1. assembler.py reproduces program.hex from program.pyro.
# 2. The four original benches in tb/ and tests/trace_tb.sv (program.pyro,
#    examples/examples_branch_loop.pyro, tests/coverage.pyro) match the
#    recorded outputs in tests/golden/. The original benches have no
#    assertions; the golden files are their outputs at archival time.
# 3. Inside the full repository, the same runs with the active, parameterized
#    rtl/alu.sv and rtl/register_file.sv (shared with Pyro-32, WIDTH defaults
#    to 16) must give identical output, so Pyro-32 work cannot silently change
#    Pyro-16 behaviour.
# Needs python3 and Icarus Verilog (iverilog, vvp).
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
core=(rtl/pyro_top.sv rtl/pyro_datapath.sv rtl/instruction_decoder.sv rtl/program_counter.sv
      rtl/instruction_memory.sv rtl/data_memory.sv rtl/test.sv)
programs=(program.pyro examples/examples_branch_loop.pyro tests/coverage.pyro)
failures=0

ok()   { echo "ok   $1"; }
fail() { echo "FAIL $1"; failures=$((failures + 1)); }

simulate() {    # LABEL ALU.sv REGISTER_FILE.sv: outputs into $work/LABEL/
    local label=$1 alu=$2 rf=$3 out="$work/$1" tb name d
    mkdir -p "$out"
    cd "$here"
    for tb in tb/*.sv; do
        name=$(basename "$tb" .sv)
        iverilog -g2012 -s "$name" -o "$work/sim" "$tb" "${core[@]}" "$alu" "$rf"
        vvp -n "$work/sim" > "$out/$name.out" 2>&1     # pyro_top_tb reads ./program.hex
    done
    for prog in "${programs[@]}"; do
        name=$(basename "$prog" .pyro)
        d="$work/$label-$name"
        mkdir -p "$d"
        cp "$prog" "$d/program.pyro"
        (cd "$d" && python3 "$here/assembler.py" > /dev/null)
        iverilog -g2012 -s trace_tb -o "$work/sim" tests/trace_tb.sv "${core[@]}" "$alu" "$rf"
        (cd "$d" && vvp -n "$work/sim") > "$out/trace_$name.out" 2>&1
    done
}

cd "$here"
mkdir "$work/asm"
cp program.pyro "$work/asm/"
(cd "$work/asm" && python3 "$here/assembler.py" > /dev/null)
if cmp -s "$work/asm/program.hex" program.hex; then
    ok "assembler.py reproduces program.hex"
else
    fail "assembler.py output differs from program.hex"
fi

simulate archive rtl/alu.sv rtl/register_file.sv
if [ "${PYRO16_RECORD:-}" = 1 ]; then
    rm -rf tests/golden
    cp -R "$work/archive" tests/golden
    echo "recorded $(ls tests/golden | wc -l | tr -d ' ') outputs in tests/golden"
fi
for golden in tests/golden/*.out; do
    name=$(basename "$golden")
    if diff -u "$golden" "$work/archive/$name" > "$work/diff"; then
        ok "golden $name"
    else
        fail "golden $name"
        cat "$work/diff"
    fi
done
if [ "$(ls tests/golden | wc -l)" -ne "$(ls "$work/archive" | wc -l)" ]; then
    fail "tests/golden and the simulated outputs list different runs"
fi
grep -q "^FINAL R1=10 R2=42 R3=42 R4=0 R5=65535 R6=7 R7=1 MEM\[10\]=42$" "$work/archive/trace_coverage.out" \
    && ok "coverage.pyro final state matches the hand-derived values" \
    || fail "coverage.pyro final state"

shared="$here/../../rtl"
if [ -f "$shared/alu.sv" ] && [ -f "$shared/register_file.sv" ]; then
    simulate shared "$shared/alu.sv" "$shared/register_file.sv"
    if diff -r "$work/archive" "$work/shared" > "$work/diff"; then
        ok "active rtl/alu.sv and rtl/register_file.sv behave identically at 16 bits"
    else
        fail "active shared modules differ from the archived Pyro-16 originals"
        cat "$work/diff"
    fi
else
    echo "skip shared-module comparison (archive used outside the repository)"
fi

if [ "$failures" -ne 0 ]; then
    echo "Pyro-16 archive: $failures check(s) failed"
    exit 1
fi
echo "Pyro-16 archive: all checks passed"
