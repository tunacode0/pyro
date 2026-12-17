#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>

int main(void) {
    assert(1);
    unsigned hash = 0;
    for (int i = -1; i < 256; ++i)
        hash = hash*31u + tolower(i)*2 + !!isprint(i);
    unsigned char a[] = {0, 128, 255}, b[] = {0, 128, 127};
    printf("ascii %x cmp %d %d %d %d\n", hash, memcmp(a,b,0), memcmp(a,b,2),
           memcmp(a,b,3)>0, memcmp(b,a,3)<0);
    printf("env %s %d %d %d\n", getenv("SDK_TEST"), getenv("SDK_TES")==NULL,
           getenv("SDK_EMPTY")[0]==0, getenv("SDK_MISSING")==NULL);
    printf("descriptors %d %d %d\n", fileno(stdin), fileno(stdout), fileno(stderr));
    FILE *f = fopen("fixture", "wb");
    if (!f) return 1;
    int fd = fileno(f);
    errno = 0;
    int terminal = isatty(fd);
    printf("file %d %d %d\n", fd >= 3, terminal, errno == ENOTTY);
    fprintf(f, "  -12 0x2a 077 42 XYZ:alpha beta\nword 99! %% -1.25e+1 .5");
    if (fclose(f)) return 2;
    errno = 0;
    terminal = isatty(fd);
    printf("closed %d %d\n", terminal, errno == EBADF);
    f = fopen("fixture", "rb");
    if (!f) return 3;
    int d=0, i=0, n=0;
    unsigned o=0;
    char s[8]={0}, line[32]={0}, ch=0;
    int count = fscanf(f," %d %i %o %*u %3s:%31[^\n]%n",&d,&i,&o,s,line,&n);
    printf("scan %d %d %d %u %s %s %d\n",count,d,i,o,s,line,n);
    count = fscanf(f," %7[a-z] %2d%c %%",s,&d,&ch);
    printf("tail %d %s %d %c %d\n",count,s,d,ch,!!feof(f));
    union { double d; unsigned long long u; } real;
    union { float f; unsigned u; } single;
    real.d = 0; single.f = 0;
    count = fscanf(f, "%lf %f", &real.d, &single.f);
    printf("decimal %d %x %x %x\n", count, (unsigned)(real.u >> 32), (unsigned)real.u, single.u);
    count = fscanf(f,"%d",&d);
    printf("eof %d %d\n",count==EOF,!!feof(f));
    fseek(f,0,SEEK_SET);
    printf("seek %d\n",!!feof(f));
    count = fscanf(f," %3[a-z]",s);
    printf("mismatch %d %d\n",count,!!feof(f));
    count = fscanf(f,"%d",&d);
    printf("retry %d %d\n",count,d);
    errno = 0;
    int bad = fseek(f,-1,SEEK_SET);
    printf("negative %d %d\n",bad!=0,errno==EINVAL);
    errno = 0;
    int wrote = fwrite("x",1,1,f);
    printf("readonly %d %d\n",wrote,errno==EBADF);
    fclose(f);
    errno = 0;
    f = fopen("no-such-file","rb");
    printf("missing %d %d\n",f==NULL,errno==ENOENT);
    return 0;
}
