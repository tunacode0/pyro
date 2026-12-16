// Exercise software floating point through the native C ABI.
int main(void) {
    int i = 37;
    double d = 1.25;
    float f = i;
    f = f * 2.0f - (float)d;
    if (d < 0.0) return 0;
    return (int)(f / 3.0f);
}
