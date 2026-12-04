/* newlib extras that upstream code uses and glibc does not provide. */
#include <stdlib.h>
#include <string.h>

char* itoa(int value, char* str, int base) {
    if(base < 2 || base > 36) {
        str[0] = '\0';
        return str;
    }
    char* p = str;
    unsigned int v = (value < 0 && base == 10) ? (unsigned int)(-(long)value) : (unsigned int)value;
    if(value < 0 && base == 10) *p++ = '-';
    char* start = p;
    do {
        unsigned int d = v % base;
        *p++ = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v /= base;
    } while(v);
    *p = '\0';
    for(char* e = p - 1; start < e; start++, e--) {
        char t = *start;
        *start = *e;
        *e = t;
    }
    return str;
}
