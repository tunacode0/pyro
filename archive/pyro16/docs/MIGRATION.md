# Pyro-16 archival: migration inventory

The audit started from main at **9f8aa61** and the work is on branch `archive-pyro16`. Ownership was decided from git history (`git log --follow`, `git show 50e3200`, `git show 6722dc9`), from every reference in tracked files (`git grep`), and from the build and test scripts. "Identical" means byte-identical to the file at tag `pyro16-original` (50e3200), checked with `cmp`.

## 1. Pyro-16 exclusive: moved with `git mv`

| original path | new path | evidence | contents |
|---|---|---|---|
| `assembler.py` | `archive/pyro16/assembler.py` | 50e3200; emits 16-bit Pyro-16 words; used only by `scripts/offline.py` to check `program.hex` | identical |
| `program.pyro` | `archive/pyro16/program.pyro` | 50e3200; input to `assembler.py` | identical |
| `program.hex` | `archive/pyro16/program.hex` | 50e3200; loaded by `instruction_memory.sv` | identical |
| `examples_branch_loop.pyro` | `archive/pyro16/examples/examples_branch_loop.pyro` | 50e3200; named in TESTING.md | identical |
| `TESTING.md` | `archive/pyro16/docs/TESTING.md` | 50e3200; describes only Pyro-16 | identical |
| `rtl/pyro_top.sv` | `archive/pyro16/rtl/pyro_top.sv` | 50e3200; not referenced by any Pyro-32 file | identical |
| `rtl/pyro_datapath.sv` | `archive/pyro16/rtl/pyro_datapath.sv` | as above | identical |
| `rtl/instruction_decoder.sv` | `archive/pyro16/rtl/instruction_decoder.sv` | as above | identical |
| `rtl/instruction_memory.sv` | `archive/pyro16/rtl/instruction_memory.sv` | as above | identical |
| `rtl/data_memory.sv` | `archive/pyro16/rtl/data_memory.sv` | as above | identical |
| `rtl/program_counter.sv` | `archive/pyro16/rtl/program_counter.sv` | as above | identical |
| `rtl/test.sv` | `archive/pyro16/rtl/test.sv` | 50e3200; "Pyro Denemesi 1" smoke module, used by no Pyro-32 build | identical |
| `tb/instruction_decoder_tb.sv` | `archive/pyro16/tb/instruction_decoder_tb.sv` | 50e3200; run only by `test16.sh` | identical |
| `tb/register_file_tb.sv` | `archive/pyro16/tb/register_file_tb.sv` | as above | identical |
| `tb/pyro_datapath_tb.sv` | `archive/pyro16/tb/pyro_datapath_tb.sv` | as above | identical |
| `tb/pyro_top_tb.sv` | `archive/pyro16/tb/pyro_top_tb.sv` | as above | identical |
| `pyro32/test16.sh` | `archive/pyro16/scripts/test16.sh` | 6722dc9 (added after the original Pyro-16 work); runs the Pyro-16 benches only | unchanged; its `cd "$(dirname "$0")/.."` now lands in the archive, which keeps the original `rtl/` + `tb/` layout |

## 2. Shared: left in place

| path | used by | handling |
|---|---|---|
| `rtl/alu.sv` | Pyro-32 (`pyro32/pyro32.sv` with `WIDTH=32`; `pyro32/test.py`, `pyro32/full_test.py`, `emu/difftest.py`) and Pyro-16 | Stays active. Parameterized in 6722dc9 with the default `WIDTH=16`. The archive holds the 50e3200 text as `archive/pyro16/rtl/alu.sv`. `scripts/check.sh` checks that both give identical Pyro-16 behaviour. |
| `rtl/register_file.sv` | as above | as above |
| `.gitignore` | both | Unchanged. Its `/*_sim`, `/rtl/pyro_sim` and `/test` entries ignore old Pyro-16 simulator outputs. |
| `scripts/offline.py` | the offline suite for both | **Compatibility fix:** five lines that ran the root `assembler.py` check and `pyro32/test16.sh` now run `archive/pyro16/scripts/check.sh` (a superset). No other change. An uncommitted edit to this file that existed at the time still applies cleanly (checked with `patch --dry-run`). |

## 3. Pyro-32 exclusive: not touched

`pyro32/` (except `test16.sh`), `emu/`, `sdk/`, `apps/`, `docs/PLATFORM_SPEC.md`, `scripts/offline.sh`, `scripts/offline.sha256`, `scripts/sdl_probe.c`, `OFFLINE_SETUP.md` and `PROJECT_STATE.md` (apart from a one-line pointer to this archive). The ignored `external/`, `offline/` and `build/` directories were not touched either.

## 4. Uncertain or not archived

| item | decision |
|---|---|
| `PROJECT_STATE.md` at 50e3200 (an assessment of Pyro-16 written when it was imported) | The current file describes Pyro-32. The historical version is copied to `docs/PROJECT_STATE_pyro16-original.md`. It was written at import time, not by the original author. |
| Ignored `dec_sim`, `rf_sim`, `pyro_sim`, `pyro_full_sim`, `test`, `rtl/pyro_sim` in the main working copy | These are compiled Icarus images from 2026-09-09. Their `:file_names` tables show they were built only from sources archived here, so no lost source is implied. They are generated, host-specific (they contain Homebrew paths), ignored, and in another worktree, so they were left alone. |
| `.DS_Store` | Finder metadata; ignored. |

## Added during archival

- `archive/pyro16/rtl/alu.sv` and `rtl/register_file.sv`: copies of the 50e3200 text.
- `docs/PROJECT_STATE_pyro16-original.md`: copy of the 50e3200 text.
- `README.md` and this file.
- `scripts/check.sh`, `tests/trace_tb.sv`, `tests/coverage.pyro` and `tests/golden/*.out`: a new self-checking regression.

The golden outputs of the four original benches and of the `program.pyro` and branch-loop traces were compared with runs made **before** any file moved (from the untouched 9f8aa61 tree, using both the active and the 50e3200 versions of the shared modules). They are identical.
