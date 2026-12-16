// Drive the real guest entry and hooks with a small test payload.
#include "doomgeneric.h"
#include <stdio.h>
#include <string.h>
#include <pyro_platform.h>
#include <sys/stat.h>
pixel_t *DG_ScreenBuffer;

void doomgeneric_Create(int argc, char **argv) {
    if (argc != 3 || strcmp(argv[2],"doom1.wad")) exit(1);
    DG_ScreenBuffer = malloc(1024000);
    DG_Init();
    if ((unsigned)DG_ScreenBuffer != PYRO_FB_BASE) exit(2);
    DG_SetWindowTitle("probe");
    DG_DrawFrame();
    DG_SleepMs(5);
    if (DG_GetTicksMs() != 105) exit(3);
    unsigned char key;
    int down;
    if (!DG_GetKey(&down,&key) || !down || key != 9) exit(4);
    if (DG_GetKey(&down,&key)) exit(5);
    FILE *f = fopen("probe","wb");
    if (!f || fwrite("abc",1,3,f) != 3 || fclose(f)) exit(6);
    f = fopen("probe","rb");
    char buf[4];
    if (!f || fseek(f,-2,SEEK_END) || ftell(f) != 1) exit(7);
    if (fread(buf,1,4,f) != 2 || buf[0]!='b' || buf[1]!='c') exit(8);
    if (fclose(f) || mkdir("dir",0755) || rename("probe","x") || remove("x")) exit(9);
    printf("OK");
}
void doomgeneric_Tick(void) { exit(42); }
