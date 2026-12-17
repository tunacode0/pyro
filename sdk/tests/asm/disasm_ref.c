/* Prints the emulator's own disassembly (emu/debug.c) of "pc word" lines on stdin;
 * the assembler tests compare sdk/asm.py's disassembler against it. */
#include <stdio.h>
#include "debug.h"

int main(void)
{
    unsigned pc, word;
    char text[128];
    while (scanf("%x %x", &pc, &word) == 2) {
        pyro_disasm(pc, word, text, sizeof text);
        puts(text);
    }
    return 0;
}
