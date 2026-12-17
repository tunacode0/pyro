#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <string.h>

int main(void) {
    char buf[160], shortbuf[4];
    int n = snprintf(buf, sizeof buf, "%*.*s|%0*.*d|%*.*f|%.*u|%*c|%*.*d",
                     -7,3,"hello", 8,4,-12, 8,2,1.25, 0,0u, 3,'x', 6,-2,7);
    printf("%d <%s>\n",n,buf);
    n = snprintf(shortbuf,sizeof shortbuf,"%*.*s",-10,-2,"hello");
    printf("%d <%s> %d\n", n,shortbuf,snprintf(NULL,0,"%*d",INT_MAX-1,1));
    printf("%lld %020llu %.0llx\n", -9223372036854775807LL-1,18446744073709551615ULL,0ULL);
    printf("ties %.0f %.0f %.1f %.30f\n",0.5,1.5,0.25,0.1);
    printf("range %.0f %.324f\n",0x1.fffffffffffffp1023,0x1p-1074);
    printf("truncated %d\n",snprintf(NULL,0,"%.*f",10000,0.5));
    errno = 0;
    n = snprintf(shortbuf, sizeof shortbuf, "%*d!",INT_MAX,1);
    printf("overflow %d %d\n",n<0,errno==EOVERFLOW);
    return 0;
}
