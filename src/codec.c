/* Shared wire-format primitives, GPL-2.0-only. */
#include "codec.h"
#include <string.h>

#ifdef OUIJA_HOST
/* The cartridge uses the register versions in codec.asm. */
uint8_t hex_value(uint8_t c) __z88dk_fastcall
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32; /* only 'A'..'F' fold onto 'a'..'f' */
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 255;
}

uint8_t valid_serial(const char *s) __z88dk_fastcall
{
    uint8_t i;
    if (strlen(s) != 16) return 0;
    for (i = 0; i < 16; i++) if (hex_value(s[i]) > 15) return 0;
    return 1;
}

uint8_t serial_pack(const char *text, uint8_t *bytes) __z88dk_callee
{
    uint8_t i, hi, lo;
    if (!text) return 0;
    for (i = 0; i < 8; ++i, text += 2) {
        hi = hex_value((uint8_t)text[0]); lo = hex_value((uint8_t)text[1]);
        if (hi > 15 || lo > 15 || (uint8_t)(text[0] - 'A') < 6 || (uint8_t)(text[1] - 'A') < 6) return 0;
        bytes[i] = (uint8_t)(hi << 4 | lo);
    }
    return !*text;
}

void serial_text(const uint8_t *bytes, char *text) __z88dk_callee
{
    static const char digits[] = "0123456789abcdef";
    uint8_t i;
    for (i = 0; i < 8; ++i) { *text++ = digits[bytes[i] >> 4]; *text++ = digits[bytes[i] & 15]; }
    *text = 0;
}

/* Highest power first by subtraction: no 16-bit / and % per digit, no reversal buffer. */
char *decimal_digits(char *out, uint16_t value) __z88dk_callee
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

/* T-36: time of day with 16-bit sums only, so no division routine is linked. In units of
   128 s a day is 675 and 2^16 = 97 * 675 + 61; the rest of the day goes in quarters of a
   second (21600 a day). */
void day_time(uint32_t seconds, uint16_t shift, uint8_t *hms) __z88dk_callee
{
    uint16_t high = (uint16_t)(seconds >> 16), units = ((uint16_t)seconds >> 7) | (high << 9), quarters;
    uint8_t n;
    high >>= 7; /* seconds >> 7 is high * 2^16 + units */
    while (units >= 675u) units -= 675u;
    for (; high; --high) units += 61u; /* below 675 + 511 * 61 */
    while (units >= 675u) units -= 675u;
    quarters = (units << 5) | (((uint8_t)seconds >> 2) & 31u);
    quarters += shift;
    if (quarters >= 21600u) quarters -= 21600u;
    for (n = 0; quarters >= 900u; quarters -= 900u) ++n;
    hms[0] = n;
    for (n = 0; quarters >= 15u; quarters -= 15u) ++n;
    hms[1] = n;
    hms[2] = (uint8_t)(((uint8_t)quarters << 2) | ((uint8_t)seconds & 3u));
}

#endif
