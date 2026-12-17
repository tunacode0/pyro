#include <stdio.h>
#define N 16
static int a[N][N], b[N][N], product[N][N];

int main(void) {
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j) {
            a[i][j] = (i*7 + j*13) % 31 - 15;
            b[j][i] = a[i][j];
        }
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            for (int k = 0; k < N; ++k)
                product[i][j] += a[i][k] * b[k][j];

    int trace = 0;
    for (int i = 0; i < N; ++i) {
        trace += product[i][i];
        for (int j = 0; j < N; ++j)
            if (product[i][j] != product[j][i]) return 1;
    }
    printf("16x16 Gram matrix trace %d\n", trace);
    return 0;
}
