#include <stdlib.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    char buf[32];
    double d = atof("-12.5");
    if (snprintf(buf,sizeof buf,"%.2f",d) != 6) return 1;
    if (strcmp(buf,"-12.50")) return 2;
    if (snprintf(buf,sizeof buf,"%f",atof("2e1")) != 9) return 3;
    if (strcmp(buf,"20.000000")) return 4;
    return 42;
}
