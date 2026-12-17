# Credits

## Creator and maintainer

**Tuna Büyükpınar** created Pyro and maintains it. He owns the project and directs it, including the Pyro-16 and Pyro-32 CPU architecture, the ISA, the RTL, the compiler, the SDK and the other core processor components.

## AI-assisted development

AI coding agents helped implement parts of Pyro under the maintainer's direction:

- **Claude Code (Anthropic):** the Pyro-32 reference emulator, the virtual platform (devices and the SDL3 frontend), the DOOM port's platform and validation work, the audio subsystem (on the `audio` branch), the SDK 0.1 assembler and command-line tool, and the Pyro-16 archive.
- **OpenAI Codex:** work on the Pyro-32 RTL, the ISA, the compiler and optimizer, the C runtime and libc, and the DoomGeneric engine build.

Git history keeps the exact record:

- Codex's commits have `Codex <codex@localhost>` as their author.
- Claude's commits carry `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` trailers.

That history has not been changed.

## Third-party software

- DoomGeneric (ozkl) and DOOM (id Software, GPL-2.0). The DOOM data file (`doom1.wad`) is not distributed with Pyro.
