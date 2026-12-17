/* File interface semantics, printed identically by host libc and by the Pyro runtime
 * over the storage MMIO. Run in an empty directory. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifndef ENOENT    /* the Pyro runtime errno.h defines only EISDIR */
#define ENOENT 2
#endif
#ifndef EEXIST
#define EEXIST 17
#endif

static char buf[300];

static void show(const char *what, long v) { printf("%s %ld\n", what, v); }

static long slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    memset(buf, 0, sizeof buf);
    long n = (long)fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    return n;
}

int main(void)
{
    FILE *f;
    show("open missing", fopen("missing.txt", "rb") != NULL);
    show("open missing errno is ENOENT", errno == ENOENT);

    f = fopen("a.txt", "wb");
    show("create", f != NULL);
    show("fwrite elems", (long)fwrite("hello, world\n", 1, 13, f));
    show("fwrite 4x3", (long)fwrite("abcdefghijkl", 4, 3, f));
    show("ftell after writes", ftell(f));
    show("fclose", fclose(f));

    f = fopen("a.txt", "rb");
    show("reopen", f != NULL);
    show("fread 5x2", (long)fread(buf, 5, 2, f));
    show("ftell", ftell(f));
    show("fread partial element (4-byte elems, 15 left)", (long)fread(buf, 4, 10, f));
    show("seek end", fseek(f, 0, SEEK_END));
    show("size via ftell", ftell(f));
    show("seek back 3 from cur", fseek(f, -3, SEEK_CUR));
    show("read last 3", (long)fread(buf, 1, 10, f));
    buf[3] = 0;
    printf("last3 %s\n", buf);
    show("seek before start fails", fseek(f, -100, SEEK_SET) != 0);
    show("ftell unchanged", ftell(f));
    show("seek past end ok", fseek(f, 100, SEEK_SET));
    show("read past end", (long)fread(buf, 1, 10, f));
    show("fwrite to read-only handle", (long)fwrite("x", 1, 1, f));
    show("fclose", fclose(f));

    f = fopen("a.txt", "wb");             /* truncate */
    fwrite("xy", 1, 2, f);
    fclose(f);
    show("truncated size", slurp("a.txt"));

    f = fopen("gap.bin", "wb");           /* write after seeking past end leaves zeros */
    fseek(f, 5, SEEK_SET);
    fwrite("Z", 1, 1, f);
    fclose(f);
    show("gap size", slurp("gap.bin"));
    show("gap bytes zero", buf[0] == 0 && buf[4] == 0 && buf[5] == 'Z');

    f = fopen("b.txt", "wb");
    fwrite("bee", 1, 3, f);
    fclose(f);
    show("rename over existing", rename("b.txt", "a.txt"));
    show("a.txt now has b", slurp("a.txt"));
    show("old name gone", fopen("b.txt", "rb") != NULL);
    show("rename missing fails", rename("nope.txt", "c.txt") != 0);
    show("remove", remove("a.txt"));
    show("remove missing fails", remove("a.txt") != 0);
    show("mkdir", mkdir("dir", 0755));
    show("mkdir existing fails", mkdir("dir", 0755) != 0);
    show("errno EEXIST", errno == EEXIST);
    f = fopen("dir/inner.txt", "wb");
    show("create inside dir", f != NULL);
    fprintf(f, "%d-%s-%x\n", 42, "pyro", 255);
    fclose(f);
    show("fprintf size", slurp("dir/inner.txt"));
    printf("fprintf text %s", buf);
    show("open dir for write fails", fopen("dir", "wb") != NULL);
    show("remove nonempty dir fails", remove("dir") != 0);
    show("remove file in dir", remove("dir/inner.txt"));
    show("remove empty dir", remove("dir"));

    /* Doom's savegame path: write temp, remove old, rename. */
    f = fopen("temp.dsg", "wb");
    for (int i = 0; i < 1000; i++) fwrite(&i, sizeof i, 1, f);
    fclose(f);
    remove("doomsav0.dsg");
    show("rename temp", rename("temp.dsg", "doomsav0.dsg"));
    f = fopen("doomsav0.dsg", "rb");
    int v = -1, sum = 0;
    while (fread(&v, sizeof v, 1, f) == 1) sum += v;
    show("sum", sum);
    fclose(f);
    remove("doomsav0.dsg");
    show("done", 0);
    return 0;
}
