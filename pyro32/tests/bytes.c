int main(void) {
    unsigned char buf[4];
    short delta = -300;
    for (int i = 0; i < 4; ++i) buf[i] = 250 + i;
    return buf[3] + delta;
}
