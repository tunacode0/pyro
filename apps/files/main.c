#include <stdio.h>

int main(void) {
    unsigned char record[256];
    for (int i = 0; i < 256; ++i) record[i] = i ^ 90;
    FILE *out = fopen("record.tmp", "wb");
    if (!out || fwrite(record, 4, 64, out) != 64 || ftell(out) != 256 || fclose(out)) return 1;
    if (rename("record.tmp", "record.bin")) return 2;
    FILE *in = fopen("record.bin", "rb");
    if (!in || fseek(in, -16, SEEK_END) || ftell(in) != 240) return 3;
    if (fread(record, 1, 32, in) != 16 || fread(record, 1, 1, in) != 0) return 4;
    for (int i = 0; i < 16; ++i) if (record[i] != ((240+i) ^ 90)) return 5;
    if (fclose(in)) return 6;
    puts("256 bytes saved, last 16 verified");
    return 0;
}
