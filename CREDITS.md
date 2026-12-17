# Credits

## Creator and maintainer

**Tuna Büyükpınar** created Pyro and maintains it. He owns the project and directs it, including the Pyro-16 and Pyro-32 CPU architecture, the ISA, the RTL, the compiler, the SDK and the other core processor components.

## AI-assisted development

AI coding agents helped implement parts of Pyro under the maintainer's direction:

- **Claude Code (Anthropic)** contributed the Pyro-32 reference emulator, virtual platform, and SDL3 frontend. Claude ported the emulator to Windows, Linux and macOS, added the CMake build system, and created the GitHub Actions matrix for native builds and CTest. Claude also contributed DoomGeneric platform integration and validation, native Doom sound effects and FM music, the SDK 0.1 assembler and CLI, and the Pyro-16 archive.
- **OpenAI Codex** contributed to the Pyro-32 ISA and RTL, compiler, optimizer, C runtime, libc, SDK 0.2 and the DoomGeneric engine build. Codex also contributed release integration and validation.

Historical Git attribution includes Codex-authored commits and Claude co-author trailers. Those commits retain their existing attribution. New routine AI-assisted commits use the maintainer's configured Git identity without automatic AI co-author trailers. This file records the AI contributions.

## Third-party software

- DoomGeneric (ozkl) and DOOM (id Software, GPL-2.0). See [third-party inventory](docs/THIRD_PARTY.md). The DOOM data file (`doom1.wad`) is not distributed with Pyro.
