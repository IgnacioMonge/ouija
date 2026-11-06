/* Shared wire-format primitives, GPL-2.0-only. */
#ifndef OUIJA_CODEC_H
#define OUIJA_CODEC_H
#include <stdint.h>

uint8_t hex_value(uint8_t c);
char *decimal_digits(char *out, uint16_t value);
#endif
