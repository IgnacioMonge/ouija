/* Memoria: the only layer that pages. Data layers copy records in and out of their region;
   nothing outside memory.c and memory.asm selects a page or reads the window. GPL-2.0-only. */
#ifndef OUIJA_MEMORY_H
#define OUIJA_MEMORY_H
#include "memory_map.h"

/* Reserves one SRAM page per region; 0 when the cartridge has none left. */
uint8_t memory_init(void);
/* A copy outside its region, or of no bytes, does nothing. */
void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee;
void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee;
#endif
