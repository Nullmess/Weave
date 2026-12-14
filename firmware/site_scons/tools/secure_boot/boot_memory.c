#include <stddef.h>
#include <stdint.h>

void* memcpy(void* d, const void* s, size_t n) {
    uint8_t* out = d; const uint8_t* in = s;
    while(n--) *out++ = *in++;
    return d;
}
void* memset(void* d, int value, size_t n) {
    uint8_t* out = d;
    while(n--) *out++ = (uint8_t)value;
    return d;
}
int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* x = a; const uint8_t* y = b;
    while(n--) { if(*x != *y) return (int)*x - (int)*y; ++x; ++y; }
    return 0;
}
void* memchr(const void* s, int value, size_t n) {
    const uint8_t* p = s;
    while(n--) { if(*p == (uint8_t)value) return (void*)p; ++p; }
    return NULL;
}
void mbedtls_platform_zeroize(void* p, size_t n) {
    volatile uint8_t* out = p;
    while(n--) *out++ = 0;
}
/* Opérations mémoire générées par le compilo ARM EABI */
void __aeabi_memcpy(void* d, const void* s, size_t n) { memcpy(d,s,n); }
void __aeabi_memcpy4(void* d, const void* s, size_t n) { memcpy(d,s,n); }
void __aeabi_memcpy8(void* d, const void* s, size_t n) { memcpy(d,s,n); }
void __aeabi_memset(void* d, size_t n, int c) { memset(d,c,n); }
void __aeabi_memset4(void* d, size_t n, int c) { memset(d,c,n); }
void __aeabi_memset8(void* d, size_t n, int c) { memset(d,c,n); }
void __aeabi_memclr(void* d, size_t n) { memset(d,0,n); }
void __aeabi_memclr4(void* d, size_t n) { memset(d,0,n); }
void __aeabi_memclr8(void* d, size_t n) { memset(d,0,n); }
