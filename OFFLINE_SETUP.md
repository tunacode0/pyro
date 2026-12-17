# Offline Pyro-32 on Apple Silicon

Prepared for macOS 27.3 arm64 at Pyro baseline `ed42ec5` (published as `1f15178`; commit IDs changed when the history's e-mail addresses were rewritten on 2026-12-17). Keep this checkout **and its ignored `offline/` directory** together. The cache is about 1.5 GiB logical size, mostly a local copy-on-write Apple Command Line Tools backup. Preserve symlinks and executable bits. A Git clone alone omits the cache.

## From the repository root

```sh
scripts/offline.sh check
scripts/offline.sh test
```

`check` verifies the cache, restores a missing DoomGeneric tree, checks the source files and runs a headless SDL3 probe. It stops on an edited upstream file. `test` includes these checks, a forced emulator build and the complete regression suite. Each command enters a macOS process sandbox denying network access and fails closed if that policy cannot be applied. Run from Terminal if an enclosing sandbox prohibits nesting.

For individual builds after verification, use

```sh
scripts/offline.sh run python3 pyro32/build_engine.py
scripts/offline.sh run make -B -C emu all
mkdir -p build
scripts/offline.sh sdl build/sdl-probe scripts/sdl_probe.c
scripts/offline.sh run build/sdl-probe
```

The emulator Makefile uses the cached SDL3 library. Rebuild after relocating the cache because the executable records the local dylib path. The runner normalizes Clang's `__FILE__` paths and supplies Icarus a temporary space-free path. Outputs are `build/doom.hex`, `build/doom.data.hex`, `build/doom.map` and all three emulator binaries in `emu/`.

## Local dependency inventory

| Under `offline/` | Contents |
|---|---|
| `tools/CommandLineTools/` | Apple Clang 21, linker, macOS 27.2 SDK, Git, Make and Python 3.9.6. Python imports use only the standard library. |
| `tools/iverilog/`, `tools/sdl3/` | Icarus 13.0 with VVP and modules, SDL3 3.4.14 headers, dylib, licenses and build receipts. No Homebrew or CMake install required. |
| `sources/` | SDL3 and Icarus release sources, DoomGeneric `e257a09527062bfb986b6e5e0780839b6cbd5b71` snapshot, Pyro Git bundle at `ed42ec5` (published as `1f15178`). No submodules or LFS pointers at the two pinned revisions. |
| `installers/` | Optional signed Python 3.14.6 macOS installer. The test runner uses the cached Apple Python. |
| `docs/` | Clang manual, LLVM IR reference, Python HTML archive, SDL3 guides, Icarus docs and license notices. SDL3 API comments are in `tools/sdl3/include/SDL3/`. |
| `SOURCES.txt`, `SHA256SUMS` | Provenance and SHA-256 inventory pinned by `scripts/offline.sha256`. The runner hashes symlinks as `link:` followed by their target. |

## Shareware data

`offline/iwads/doom1.wad` is the local test IWAD from the [original DOOM 1.9 shareware distribution](https://legacy.doomworld.com/idgames/idstuff/doom/doom19s). SHA-256 `1d7d43be501e67d927e415e0b8f3e29c3bf33075e859721816f652a526cac771`.

id Software retains copyright. The distribution notice in `DOOMS_19.DAT` invites sharing the original release. Keep `doom19s.zip` intact with its notices. Separate redistribution rights for the extracted WAD were not established. See `iwads/NOTICE.txt` and `readme.txt`. Keep the Apple backup and the entire cache private.

## Verification and limits

On 2026-12-16 the network-denied suite passed in this checkout and in a clean local clone restored from the Git bundle, setup scripts and cache. Both produced identical code, data and symbol maps. The run verified 86,769 cached files/links, the legacy assembler and four trace benches, Pyro-32 tests, 50,000 float vectors, 80/80 engine units, zero unresolved symbols, full-memory boot tests and 445/445 emulator–RTL comparisons. The last local log is `build/offline-test.log`.

The integrated platform suite now exercises SDL3 with dummy video and the cached IWAD through save and reload. See [PROJECT_STATE.md](PROJECT_STATE.md) for current results and launch commands. This cache assumes the existing macOS system libraries, signing tools and sandbox support. A fresh macOS installation, separately installable Apple developer package and non-Mac toolchains are outside this cache. The Apple tools snapshot is for local use only.
