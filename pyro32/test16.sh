#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp)
trap 'rm -f "$out"' EXIT
for bench in tb/*.sv; do
    iverilog -g2012 -s "$(basename "$bench" .sv)" -o "$out" "$bench" rtl/*.sv
    vvp "$out"
done
