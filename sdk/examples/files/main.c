/* Files through stdio: the platform's storage device, confined to --data-dir. */
#include <stdio.h>
#include <string.h>

int main(void)
{
    FILE *f = fopen("notes.txt", "w");
    if (!f) {
        printf("cannot create notes.txt (run with --data-dir DIR)\n");
        return 1;
    }
    for (int i = 1; i <= 3; i++)
        fprintf(f, "line %d: %d squared is %d\n", i, i, i * i);
    fclose(f);

    char line[64];
    int count = 0;
    f = fopen("notes.txt", "r");
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    size_t got = fread(line, 1, sizeof line - 1, f);
    line[got] = 0;
    fclose(f);
    for (size_t i = 0; i < got; i++)
        count += line[i] == '\n';
    printf("notes.txt: %ld bytes, first %u bytes hold %d lines\n", size, (unsigned)got, count);
    *strchr(line, '\n') = 0;           /* print the first line */
    printf("%s\n", line);
    if (rename("notes.txt", "notes.old") || remove("notes.old")) {
        printf("rename or remove failed\n");
        return 1;
    }
    printf("renamed and removed\n");
    return 0;
}
