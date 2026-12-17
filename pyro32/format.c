#include <stdio.h>
#include <string.h>

typedef unsigned long long U64;
typedef struct { FILE *file; char *buf; unsigned size, count; } Output;

static void put(Output *o, char ch) {
    if (o->file) {
        if (o->count == (unsigned)-1) return;
        if (fwrite(&ch, 1, 1, o->file) != 1) { o->count = (unsigned)-1; return; }
    }
    else if (o->count+1 < o->size) o->buf[o->count] = ch;
    ++o->count;
}

// Fixed decimal conversion for engine diagnostics and configuration values.
static char *decimal(char *end, U64 x, int precision) {
    int exp = (x >> 52) & 2047;
    U64 m = x & 0xfffffffffffffULL;
    if (exp == 2047) return m ? "nan" : "inf";
    if (exp) m |= 1ULL<<52;
    else exp = 1;
    if (precision < 0) precision = 6;
    if (precision > 9) precision = 9;
    int shift = 1075-exp;
    for (int i=0; i<precision; ++i) {
        while (m >= (1ULL<<60)) { m >>= 1; --shift; }
        m *= 10;
    }
    if (shift >= 64) m = 0;
    else if (shift > 0) m = (m >> shift) + ((m >> (shift-1)) & 1);
    else if (shift <= -64 || m > (~0ULL >> -shift)) return "overflow";
    else m <<= -shift;
    int digits = 0;
    do {
        if (digits == precision && precision) *--end = '.';
        U64 q = m/10;
        *--end = '0'+(unsigned)(m-q*10);
        m = q;
        ++digits;
    } while (m || digits <= precision);
    return end;
}

static int format(Output *out, const char *fmt, va_list ap) {
    while (*fmt) {
        if (*fmt != '%') { put(out,*fmt++); continue; }
        ++fmt;
        int left = 0, zero = 0;
        while (*fmt == '-' || *fmt == '0') {
            if (*fmt == '-') left = 1;
            else zero = 1;
            ++fmt;
        }
        int width = 0, prec = -1;
        while (*fmt >= '0' && *fmt <= '9') width = width*10+(*fmt++-'0');
        if (*fmt == '.') {
            ++fmt; prec = 0;
            while (*fmt >= '0' && *fmt <= '9') prec = prec*10+(*fmt++-'0');
        }
        if (*fmt == 'l' || *fmt == 'z') ++fmt;
        if (!*fmt) break;
        char code = *fmt++;
        char buf[48];
        char *s = buf+47;
        *s = 0;
        int neg = 0, pointer = 0, zeros = 0;
        if (code == 's') {
            s = va_arg(ap,char *);
            if (!s) s = "(null)";
        } else if (code == 'c') *--s = va_arg(ap,int);
        else if (code == '%') *--s = '%';
        else if (code == 'f') {
            U64 bits = va_arg(ap,U64);
            neg = bits >> 63;
            s = decimal(s,bits,prec);
        } else {
            unsigned base = 10;
            if (code == 'x' || code == 'X' || code == 'p') base = 16;
            else if (code == 'o') base = 8;
            else if (code != 'd' && code != 'i' && code != 'u') return -1;
            unsigned n = va_arg(ap,unsigned);
            if ((code == 'd' || code == 'i') && (int)n < 0) { neg=1; n=-n; }
            pointer = code == 'p';
            do {
                unsigned digit = n%base;
                if (digit < 10) *--s = '0'+digit;
                else *--s = (code == 'X' ? 'A' : 'a')+digit-10;
                n /= base;
            } while (n);
            if (prec >= 0) {
                zero = 0;
                if (prec > buf+47-s) zeros = prec-(buf+47-s);
            }
        }
        int len = 0;
        if (code == 'c') len = 1;
        else while ((code != 's' || prec < 0 || len < prec) && s[len]) ++len;
        int pad = width-len-zeros-neg-2*pointer;
        if (!left && !zero) while (pad-- > 0) put(out,' ');
        if (neg) put(out,'-');
        if (pointer) { put(out,'0'); put(out,'x'); }
        if (zero && !left) while (pad-- > 0) put(out,'0');
        while (zeros-- > 0) put(out,'0');
        for (int i=0; i<len; ++i) put(out,s[i]);
        if (left) while (pad-- > 0) put(out,' ');
    }
    return out->count;
}

int vsnprintf(char *s, size_t n, const char *fmt, va_list ap) {
    Output out = {NULL,s,n,0};
    int count = format(&out,fmt,ap);
    if (n) s[out.count < n ? out.count : n-1] = 0;
    return count;
}
int snprintf(char *s, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    int count = vsnprintf(s,n,fmt,ap);
    va_end(ap);
    return count;
}
int vfprintf(FILE *f, const char *fmt, va_list ap) {
    Output out = {f,NULL,0,0};
    return format(&out,fmt,ap);
}
int fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    int count = vfprintf(f,fmt,ap);
    va_end(ap);
    return count;
}
int printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    int count = vfprintf(stdout,fmt,ap);
    va_end(ap);
    return count;
}
