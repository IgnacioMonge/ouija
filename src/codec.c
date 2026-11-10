/* Shared wire-format primitives, GPL-2.0-only. */
#include "codec.h"

uint8_t hex_value(uint8_t c) SPXN_FASTCALL
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32; /* only 'A'..'F' fold onto 'a'..'f' */
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 255;
}

/* Highest power first by subtraction: no 16-bit / and % per digit, no reversal buffer. */
char *decimal_digits(char *out, uint16_t value) SPXN_CALLEE
{
    static const uint16_t powers[] = {10000u, 1000u, 100u, 10u};
    uint8_t i, lead = 1;
    char digit;
    for (i = 0; i < 4; ++i) {
        for (digit = '0'; value >= powers[i]; value -= powers[i]) ++digit;
        if (digit != '0') lead = 0;
        if (!lead) *out++ = digit;
    }
    *out++ = '0' + (uint8_t)value;
    *out = 0;
    return out;
}
