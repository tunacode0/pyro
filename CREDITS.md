# Credits

## Creator and maintainer

**Tuna Büyükpınar** created Pyro and maintains it. Tuna Büyükpınar owns the project and directs it, including the Pyro-16 and Pyro-32 CPU architecture, the ISA, the RTL, the compiler, the SDK and the other core processor components, and made its licensing decisions.

## AI-assisted development

AI coding agents helped implement parts of Pyro under the maintainer's direction:

- **Claude Code (Anthropic)** contributed the Pyro-32 reference emulator, virtual platform, and SDL3 frontend. Claude ported the emulator to Windows, Linux and macOS, added the CMake build system, and created the GitHub Actions matrix for native builds and CTest. Claude also contributed DoomGeneric platform integration and validation, native Doom sound effects and FM music, the SDK 0.1 assembler and CLI, and the Pyro-16 archive. For publication, Claude carried out the licensing plan: the component audit, the license texts, notices and `LICENSING.md`, and the review of DoomGeneric's license grants. Claude also wrote the project README and corrected commit references after the history's e-mail rewrite.
- **OpenAI Codex** contributed to the Pyro-32 ISA and RTL, compiler, optimizer, C runtime, libc, SDK 0.2 and the DoomGeneric engine build. Codex also contributed release integration and validation.

Historical Git attribution includes Codex-authored commits and Claude co-author trailers. Those commits retain their existing attribution. New routine AI-assisted commits use the maintainer's configured Git identity without automatic AI co-author trailers. This file records the AI contributions.

## Third-party software

- DoomGeneric (ozkl) and DOOM (id Software), GPL version 2. The Doom source is fetched at build time and not stored in this repository. The DOOM data file (`doom1.wad`) is not distributed with Pyro.
- SDL 3 (Sam Lantinga and the SDL contributors), zlib license. It is used by the windowed emulator frontend, and fetched at build time when no installed SDL3 is found.
- Icarus Verilog and Clang/LLVM are build tools only and are not redistributed.

See the [third-party inventory](docs/THIRD_PARTY.md) and [LICENSING.md](LICENSING.md).
