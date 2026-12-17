#include <ctype.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    char line[] = "  red   green\tblue  ";
    int end = 0, words = 0;
    for (int i = 0; line[i]; ++i) {
        unsigned char c = line[i];
        if (isspace(c)) continue;
        if (!i || isspace((unsigned char)line[i-1])) {
            if (words++) line[end++] = ',';
        }
        line[end++] = toupper(c);
    }
    line[end] = 0;
    if (words != 3 || strcmp(line, "RED,GREEN,BLUE") || strstr(line, "GREEN") != line+4) return 1;
    memmove(line, line+4, strlen(line+4)+1);
    if (strcmp(line, "GREEN,BLUE")) return 2;
    printf("%d words, tail %s\n", words, line);
    return 0;
}
