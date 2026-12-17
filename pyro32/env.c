/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>

extern char *pyro_environment[];

char *getenv(const char *name) {
    if (!*name || strchr(name, '=')) return NULL;
    size_t n = strlen(name);
    for (int i=0; pyro_environment[i]; ++i) {
        char *entry = pyro_environment[i];
        if (!strncmp(entry, name, n) && entry[n] == '=') return entry+n+1;
    }
    return NULL;
}
