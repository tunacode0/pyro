// Storage: a write/read/rename/remove round trip in the data directory, then
// the WAD header and first directory entries of doom1.wad if one is exposed.
#include <stdio.h>
#include <sys/stat.h>

struct lump { int pos, size; char name[8]; };

int main(void) {
    char buf[32];
    int made = mkdir("demo", 0755);
    FILE *f = fopen("demo/note.txt", "w");
    if (!f || fwrite("pyro storage\n", 1, 13, f) != 13 || fclose(f)) {
        printf("cannot write demo/note.txt (mkdir %d)\n", made);
        return 1;
    }
    f = fopen("demo/note.txt", "r");
    unsigned n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    buf[n] = 0;
    if (f) fclose(f);
    printf("read back %u bytes: %s", n, buf);
    int renamed = rename("demo/note.txt", "demo/old.txt");
    int removed = remove("demo/old.txt");
    printf("rename %d, remove %d, reopen %s\n", renamed, removed,
           fopen("demo/old.txt", "r") ? "found" : "missing");

    f = fopen("doom1.wad", "rb");
    if (!f) {
        printf("no doom1.wad\n");
        return 0;
    }
    char id[5] = {0};
    int header[2];
    fread(id, 1, 4, f);
    fread(header, 4, 2, f);
    fseek(f, 0, SEEK_END);
    printf("%s: %d lumps, %ld bytes\n", id, header[0], ftell(f));
    fseek(f, header[1], SEEK_SET);
    for (int i = 0; i < header[0] && i < 4; ++i) {
        struct lump l;
        char name[9] = {0};
        if (fread(&l, sizeof l, 1, f) != 1) return 2;
        for (int j = 0; j < 8; ++j) name[j] = l.name[j];
        printf("  %-8s %d bytes at %d\n", name, l.size, l.pos);
    }
    fclose(f);
    return 0;
}
