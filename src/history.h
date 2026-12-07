/* Chat history rows in cartridge SRAM, until power-off. GPL-2.0-only. */
#ifndef OUIJA_HISTORY_H
#define OUIJA_HISTORY_H

#include "storage_read.h"

/* text is a row as history_read returns it: kind, space, up to CHAT_WIDTH characters. It comes
   back in upper case, with ` { | } ~ as @ [ \ ] ^. 0 for any other text or without the chat's page. */
uint8_t history_write(uint16_t key, const char *text) __z88dk_callee;

#endif
