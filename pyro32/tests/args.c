#include "m_argv.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static char *argv[] = {"dir/bin/pyro", "-IWAD", "data.wad", "-end"};
int main(void) {
    myargc = 4;
    myargv = argv;
    if (M_CheckParm("-iwad") != 1) return 1;
    if (M_CheckParmWithArgs("-end", 1)) return 2;
    if (strcmp(M_GetExecutableName(), "pyro")) return 3;
    if (M_ParmExists("-missing")) return 4;
    if (toupper('q') != 'Q') return 5;
    if (atoi(" \t-123x") != -123) return 6;
    if (strncasecmp("Wx!", "wx?", 2)) return 7;
    if (strncmp("x", "y", 1) >= 0) return 8;
    char buf[6];
    strncpy(buf, "abba", sizeof buf);
    if (buf[5] != 0) return 9;
    if (strstr(buf, "ba") != buf+2) return 10;
    if (strchr(buf, 0) != buf+4) return 11;
    return 42;
}
