/* Shared wire-format primitives, GPL-2.0-only. */
#include "codec.h"

uint8_t hex_value(uint8_t c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 255;
}

char *decimal_digits(char *out, uint16_t value)
{
    char digits[5];
    uint8_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    do { *out++ = digits[--count]; } while (count);
    *out = 0;
    return out;
}
