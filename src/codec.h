/* Shared wire-format primitives, GPL-2.0-only. */
#ifndef OUIJA_CODEC_H
#define OUIJA_CODEC_H
#include <stdint.h>
#include "spxn.h" /* SPXN_FASTCALL, SPXN_CALLEE; empty on host builds */

uint8_t hex_value(uint8_t c) SPXN_FASTCALL;
char *decimal_digits(char *out, uint16_t value) SPXN_CALLEE;
#endif
