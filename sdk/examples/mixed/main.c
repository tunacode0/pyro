/* C and assembly in one program: the same CRC-32 in both, compared. */
#include <stdio.h>
#include <string.h>

unsigned crc32_asm(const unsigned char *data, unsigned length);   /* crc32.s */

static unsigned crc32_c(const unsigned char *data, unsigned length)
{
    unsigned crc = 0xffffffffu;
    for (unsigned i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = crc >> 1 ^ (0xedb88320u & -(crc & 1));
    }
    return ~crc;
}

int main(void)
{
    static unsigned char buffer[4096];
    const char *text = "The quick brown fox jumps over the lazy dog";
    unsigned a = crc32_c((const unsigned char *)text, strlen(text));
    unsigned b = crc32_asm((const unsigned char *)text, strlen(text));
    printf("crc32(\"%s\")\n  C   %08x\n  asm %08x\n", text, a, b);
    for (unsigned i = 0; i < sizeof buffer; i++)
        buffer[i] = (unsigned char)(i * 7 + (i >> 5));
    a = crc32_c(buffer, sizeof buffer);
    b = crc32_asm(buffer, sizeof buffer);
    printf("4096-byte buffer: %s (%08x)\n", a == b ? "match" : "MISMATCH", a);
    return a != b;
}
