/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef unsigned long long U64;
typedef struct { FILE *file; char *buf; unsigned size, count; } Output;

#define INT_LIMIT 2147483647
#define FAILED ((unsigned)-1)

static int overflow(void) {
    errno = EOVERFLOW;
    return -1;
}

static void put(Output *o, char ch) {
    if (o->count == FAILED) return;
    if (o->count == INT_LIMIT) { overflow(); o->count = FAILED; return; }
    if (o->file) {
        if (fwrite(&ch, 1, 1, o->file) != 1) { o->count = FAILED; return; }
    }
    else if (o->count+1 < o->size) o->buf[o->count] = ch;
    ++o->count;
}

static void repeat(Output *out, char byte, unsigned count) {
    if (out->count == FAILED) return;
    if (count > INT_LIMIT-out->count) {
        overflow();
        out->count = FAILED;
        return;
    }
    while (count && out->count != FAILED && (out->file || out->count+1 < out->size)) {
        put(out,byte);
        --count;
    }
    if (out->count != FAILED) out->count += count;
}

static int field(const char **format) {
    const char *s = *format;
    int value = 0;
    while (*s >= '0' && *s <= '9') {
        int digit = *s++-'0';
        if (value > (INT_LIMIT-digit)/10) return overflow();
        value = value*10+digit;
    }
    *format = s;
    return value;
}

// Exact decimal digits of binary64. For a negative binary exponent,
// multiply by powers of five and track the decimal point separately.
static void decimal(char *out, U64 bits, int precision, int *tail) {
    int exp = (bits >> 52) & 2047;
    U64 mantissa = bits & 0xfffffffffffffULL;
    if (exp == 2047) {
        memcpy(out, mantissa ? "nan" : "inf", 4);
        return;
    }
    if (exp) mantissa |= 1ULL << 52;
    int power = mantissa ? (exp ? exp : 1)-1075 : 0;
    int scale = power < 0 ? -power : 0;
    unsigned limbs[100];
    const unsigned radix = 100000000;
    int used = 0;
    do {
        U64 next = mantissa/radix;
        limbs[used++] = mantissa-next*radix;
        mantissa = next;
    } while (mantissa);
    for (int i=0; i<(power < 0 ? -power : power); ++i) {
        unsigned carry = 0;
        for (int j=0; j<used; ++j) {
            unsigned word = limbs[j]*(power < 0 ? 5 : 2)+carry;
            carry = word/radix;
            limbs[j] = word%radix;
        }
        if (carry) limbs[used++] = carry;
    }
    unsigned char digits[801];
    int len = 0;
    for (int i=0; i<used; ++i) {
        unsigned word = limbs[i];
        for (int j=0; j<8 && (word || i<used-1 || !len); ++j) {
            digits[len++] = word%10;
            word /= 10;
        }
    }
    int shown = precision < scale ? precision : scale;
    int drop = scale-shown;
    if (drop > 0 && drop <= len) {
        int up = digits[drop-1] > 5;
        if (digits[drop-1] == 5) {
            up = drop < len && (digits[drop] & 1);
            for (int i=0; !up && i<drop-1; ++i) if (digits[i]) up = 1;
        }
        if (up) {
            int i = drop;
            while (i < len && digits[i] == 9) digits[i++] = 0;
            if (i == len) digits[len++] = 1;
            else ++digits[i];
        }
    }
    int high = len-1 > scale ? len-1 : scale;
    for (int i=high; i>=drop; --i) {
        *out++ = '0' + (i < len ? digits[i] : 0);
        if (i == scale && precision) *out++ = '.';
    }
    *out = 0;
    *tail = precision-shown;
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
        int width = 0, prec = -1, wide_int = 0;
        if (*fmt == '*') {
            ++fmt;
            width = va_arg(ap,int);
            if (width == -INT_LIMIT-1) return overflow();
            if (width < 0) { left = 1; width = -width; }
        } else {
            width = field(&fmt);
            if (width < 0) return -1;
        }
        if (*fmt == '.') {
            ++fmt;
            if (*fmt == '*') {
                ++fmt;
                prec = va_arg(ap,int);
                if (prec < 0) prec = -1;
            } else {
                prec = field(&fmt);
                if (prec < 0) return -1;
            }
        }
        if (*fmt == 'l' || *fmt == 'z') {
            if (*fmt++ == 'l' && *fmt == 'l') { ++fmt; wide_int = 1; }
        }
        if (!*fmt) break;
        char code = *fmt++;
        char buf[48];
        char fixed[1100];
        char *s = buf+47;
        *s = 0;
        int neg = 0, pointer = 0, zeros = 0, tail = 0;
        if (code == 's') {
            s = va_arg(ap,char *);
            if (!s) s = "(null)";
        } else if (code == 'c') *--s = va_arg(ap,int);
        else if (code == '%') *--s = '%';
        else if (code == 'f') {
            union { double value; U64 bits; } argument;
            argument.value = va_arg(ap,double);
            U64 bits = argument.bits;
            neg = bits >> 63;
            decimal(fixed,bits,prec < 0 ? 6 : prec,&tail);
            s = fixed;
            if (((bits >> 52) & 2047) == 2047) zero = 0;
        } else {
            unsigned base = 10;
            if (code == 'x' || code == 'X' || code == 'p') base = 16;
            else if (code == 'o') base = 8;
            else if (code != 'd' && code != 'i' && code != 'u') return -1;
            U64 n;
            int signed_int = code == 'd' || code == 'i';
            if (wide_int && signed_int) n = va_arg(ap,long long);
            else if (wide_int) n = va_arg(ap,U64);
            else if (signed_int) n = (unsigned)va_arg(ap,int);
            else if (code == 'p') n = (unsigned)va_arg(ap,void *);
            else n = va_arg(ap,unsigned);
            if (signed_int &&
                (wide_int ? (n >> 63) != 0 : ((unsigned)n >> 31) != 0)) {
                neg = 1;
                if (wide_int) n = -n;
                else n = -(unsigned)n;
            }
            pointer = code == 'p';
            if (n || prec != 0 || pointer) do {
                unsigned digit;
                if (wide_int) {
                    U64 next = n/base;
                    digit = n-next*base;
                    n = next;
                } else {
                    unsigned word = n;
                    digit = word%base;
                    n = word/base;
                }
                if (digit < 10) *--s = '0'+digit;
                else *--s = (code == 'X' ? 'A' : 'a')+digit-10;
            } while (n);
            if (prec >= 0) {
                zero = 0;
                if (prec > buf+47-s) zeros = prec-(buf+47-s);
            }
        }
        int len = 0;
        if (code == 'c') len = 1;
        else while ((code != 's' || prec < 0 || len < prec) && s[len]) ++len;
        unsigned length = (unsigned)len+zeros+neg+2*pointer+tail;
        unsigned pad = (unsigned)width > length ? (unsigned)width-length : 0;
        if (!left && !zero) repeat(out,' ',pad);
        if (neg) put(out,'-');
        if (pointer) { put(out,'0'); put(out,'x'); }
        if (zero && !left) repeat(out,'0',pad);
        repeat(out,'0',zeros);
        for (int i=0; i<len; ++i) put(out,s[i]);
        repeat(out,'0',tail);
        if (left) repeat(out,' ',pad);
        if (out->count == FAILED) return -1;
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
