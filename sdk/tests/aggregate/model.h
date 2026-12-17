typedef struct { int a, b; } Pair;
typedef struct { int num; } One;
typedef union { unsigned long long bits; double value; } Number;
Pair transform(int a,int b,int c,int d,int e, Pair value, Number unit, One delta);
Number bump(Number n);
