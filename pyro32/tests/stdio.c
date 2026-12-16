#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(void) {
    char buffer[48];
    if (snprintf(buffer, sizeof buffer, "%02i %.3s %x %i", 3, "test", 255, -21) != 13) return 1;
    if (strcmp(buffer,"03 tes ff -21")) return 2;
    if (snprintf(buffer,4,"hello") != 5 || strcmp(buffer,"hel")) return 3;
    int value;
    if (sscanf(" 0x2a"," 0x%x",&value) != 1 || value != 42) return 4;
    if (sscanf("010","%i",&value) != 1 || value != 8) return 5;
    if (sscanf(" -17","%d",&value) != 1 || value != -17) return 6;
    if (system(NULL) || system("not supported") != -1) return 7;
    return 42;
}
