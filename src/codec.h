/* Shared wire-format primitives, GPL-2.0-only. */
#ifndef OUIJA_CODEC_H
#define OUIJA_CODEC_H
#include "abi.h"

uint8_t hex_value(uint8_t c) __z88dk_fastcall;
uint8_t valid_serial(const char *s) __z88dk_fastcall;
/* MATCH's 16 lowercase hex digits as 8 bytes, and back; pack returns 0 for anything else. */
uint8_t serial_pack(const char *text, uint8_t *bytes) __z88dk_callee;
void serial_text(const uint8_t *bytes, char *text) __z88dk_callee;
char *decimal_digits(char *out, uint16_t value) __z88dk_callee;
/* hms = hour, minute, second of seconds (any epoch on a day boundary) plus shift quarters
   of a second, shift < 21600. */
void day_time(uint32_t seconds, uint16_t shift, uint8_t *hms) __z88dk_callee;
#endif
