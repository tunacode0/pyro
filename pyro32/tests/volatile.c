static volatile unsigned word;
int main(void) {
    volatile unsigned char b;
    volatile unsigned short h;
    word = 0x10000;
    b = 254;
    h = 513;
    word += h - b;
    return word == 0x10103 ? 42 : 1;
}
