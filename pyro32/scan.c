/* SPDX-License-Identifier: MIT */
// Seekable guest streams. Look ahead one byte, leaving the delimiter unread.
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>

static int take(FILE *f) {
    unsigned char c;
    return fread(&c,1,1,f) == 1 ? c : EOF;
}

static void back(FILE *f, int c) {
    if (c != EOF) fseek(f,-1,SEEK_CUR);
}

static int digit(int c) {
    if (c >= '0' && c <= '9') return c-'0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c-'a'+10 : 16;
}

static int contains(const char *s, const char *end, int c) {
    while (s < end) {
        int lo = (unsigned char)*s++;
        if (end-s >= 2 && *s == '-') {
            if (lo <= c && c <= (unsigned char)s[1]) return 1;
            s += 2;
        } else if (lo == c) return 1;
    }
    return 0;
}

static void number(void *dst, int length, unsigned long long value) {
    if (length == -2) *(unsigned char *)dst = value;
    else if (length == -1) *(unsigned short *)dst = value;
    else if (length == 2) *(unsigned long long *)dst = value;
    else *(unsigned *)dst = value;
}

int fscanf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    int matched = 0, converted = 0;
    long start = ftell(f);
    if (start < 0) { va_end(ap); return EOF; }
    while (*fmt) {
        int spec = *fmt++;
        if (isspace(spec)) {
            int c = take(f);
            while (isspace(c)) c = take(f);
            back(f,c);
            continue;
        }
        if (spec != '%' || *fmt == '%') {
            if (spec == '%') ++fmt;
            int c = take(f);
            if (c == EOF) goto input_failure;
            if (c != spec) { back(f,c); break; }
            continue;
        }
        int skip = *fmt == '*';
        if (skip) ++fmt;
        int width = 0, length = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            if (width > 214748363) goto invalid;
            width = width*10 + *fmt++ - '0';
        }
        if (*fmt == 'h') {
            length = -1; ++fmt;
            if (*fmt == 'h') { --length; ++fmt; }
        } else if (*fmt == 'l') {
            length = 1; ++fmt;
            if (*fmt == 'l') { ++length; ++fmt; }
        } else if (*fmt == 'z') { length = 1; ++fmt; }
        spec = *fmt++;
        if (!width) width = spec == 'c' ? 1 : 2147483647;
        if (spec == 'n') {
            if (!skip) number(va_arg(ap,void *), length, ftell(f)-start);
            continue;
        }
        const char *set = fmt;
        int inverse = 0;
        if (spec == '[') {
            if (*fmt == '^') { ++fmt; inverse = 1; }
            set = fmt;
            if (*fmt == ']') ++fmt;
            while (*fmt && *fmt != ']') ++fmt;
            if (!*fmt) goto invalid;
            ++fmt;
        }
        int c = take(f);
        if (spec != 'c' && spec != '[')
            while (isspace(c)) c = take(f);
        if (c == EOF) goto input_failure;
        if (spec == 's' || spec == 'c' || spec == '[') {
            if (length) { back(f,c); goto invalid; }
            char *out = skip ? NULL : va_arg(ap,char *);
            int n = 0;
            while (c != EOF) {
                if ((spec == 's' && isspace(c)) ||
                    (spec == '[' && contains(set,fmt-1,c) == inverse)) break;
                if (out) out[n] = c;
                ++n;
                if (n == width) { c = EOF; break; }
                c = take(f);
            }
            back(f,c);
            if (!n) break;
            if (out && spec != 'c') out[n] = 0;
        } else if (spec == 'f' || spec == 'e' || spec == 'g' ||
                   spec == 'F' || spec == 'E' || spec == 'G') {
            // Decimal fields use the existing guest decimal-to-binary64 parser.
            char text[128];
            int n = 0, digits = 0, dot = 0, exponent = 0;
            if (length != 0 && length != 1) { back(f,c); goto invalid; }
            for (;;) {
                if (c >= '0' && c <= '9') ++digits;
                else if ((c == '-' || c == '+') &&
                         (!n || text[n-1] == 'e' || text[n-1] == 'E')) {
                    // Leading sign or exponent sign.
                } else if (c == '.' && !dot && !exponent) dot = 1;
                else if ((c == 'e' || c == 'E') && digits && !exponent) {
                    exponent = 1;
                    digits = 0;
                } else break;
                if (n == 127) { back(f,c); errno = EOVERFLOW; goto done; }
                text[n++] = c;
                c = --width ? take(f) : EOF;
            }
            back(f,c);
            if (!digits) break;
            if (!skip) {
                text[n] = 0;
                double value = atof(text);
                if (length) *va_arg(ap,double *) = value;
                else *va_arg(ap,float *) = (float)value;
            }
        } else if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'o' ||
                   spec == 'x' || spec == 'X') {
            int neg = c == '-';
            if (neg || c == '+') c = --width ? take(f) : EOF;
            int base = spec == 'o' ? 8 : (spec == 'x' || spec == 'X') ? 16 : 10;
            int any = 0;
            if (c == '0' && (spec == 'i' || base == 16)) {
                any = 1;
                if (spec == 'i') base = 8;
                c = --width ? take(f) : EOF;
                if (c == 'x' || c == 'X') {
                    base = 16;
                    c = --width ? take(f) : EOF;
                }
            }
            unsigned long long value = 0;
            while (digit(c) < base) {
                any = 1;
                value = value * base + digit(c);
                c = --width ? take(f) : EOF;
            }
            back(f,c);
            if (!any) break;
            if (!skip) number(va_arg(ap,void *),length,neg ? -value : value);
        } else {
            back(f,c);
            goto invalid;
        }
        converted = 1;
        if (!skip) ++matched;
    }
    goto done;
invalid:
    errno = EINVAL;
    goto done;
input_failure:
    if (!converted) matched = EOF;
done:
    va_end(ap);
    return matched;
}
