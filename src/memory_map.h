/* Memoria: the cartridge SRAM regions and their sizes. One region per reserved 4 KB page, seen
   through the Page B window. Owners size their region from client_limits.h; memory.c checks
   that each fits its page. GPL-2.0-only. */
#ifndef OUIJA_MEMORY_MAP_H
#define OUIJA_MEMORY_MAP_H
#include "client_limits.h"
#include "messages.h"

#define MEMORY_PAGE_BYTES 4096u
#define MEMORY_WINDOW 0x2000u /* Page B, while the cartridge is paged in */
#define MEMORY_OWNER 0x4Fu    /* RESERVEPAGE owner tag: 'O' */

/* Contactos: per slot, the binary serial then the name and its NUL. */
#define MEMORY_DIRECTORY 0
#define MEMORY_CONTACT_BYTES 21u
#define MEMORY_DIRECTORY_BYTES (MAX_CONTACTS * MEMORY_CONTACT_BYTES)
/* Conversaciones: per chat, the draft and its NUL. */
#define MEMORY_DRAFTS 1
#define MEMORY_DRAFT_BYTES (TEXT_MAX + 1u)
#define MEMORY_DRAFTS_BYTES (MAX_CHATS * MEMORY_DRAFT_BYTES)
/* Persistencia: the favourite list, then the blocked list, each as its file holds it. */
#define MEMORY_LISTS 2
#define MEMORY_LISTS_BYTES (2u * SAVED_LIST_BYTES)
/* Cold data, written once at boot: the notice catalogue (messages.h), then the v40 frame and
   the notices catalogue. A separate assets page (MEMORY_ASSETS) holds the frame, four themes,
   and menu strip, and regions 5..7 hold the code overlays. The loader stages assets and overlays
   from MEMORY_COLD_LOAD into SRAM before memory_boot copies MEMORY_COLD from there. */
#define MEMORY_COLD 3
#define MEMORY_CATALOG_BYTES (MESSAGE_COUNT * MESSAGE_BYTES)
#define MEMORY_ASSETS 4
#define MEMORY_FRAME_AT 0u
#define MEMORY_FRAME_SLOT 560u
#define MEMORY_THEMES_AT (MEMORY_FRAME_AT + MEMORY_FRAME_SLOT)
#define MEMORY_THEME_SLOT 76u
/* The taboption strip, raw: four label scanlines of 30 cells, then the reference rail's 32
   attributes. */
#define MEMORY_MENU_AT (MEMORY_THEMES_AT + 4u * MEMORY_THEME_SLOT)
#define MEMORY_MENU_BYTES 152u
#define MEMORY_ASSETS_BYTES (MEMORY_MENU_AT + MEMORY_MENU_BYTES)
#define MEMORY_OVL_FIRST 5
#define MEMORY_OVL_COUNT 3
#define OVL_MATCH 0
#define OVL_SAVED 1
#define OVL_PANELS 2
#define OVERLAY_SLOT_BYTES 3840u
#define OVL_MATCH_BSS_BYTES 768u
#define MEMORY_COLD_LOAD 0x4000u
#define MEMORY_REGIONS (MEMORY_OVL_FIRST + MEMORY_OVL_COUNT)
/* Optional history mirrors never take pages needed by the eight mandatory regions. */
#define MEMORY_HISTORY MEMORY_REGIONS
#define MEMORY_TOTAL_REGIONS (MEMORY_REGIONS + MAX_CHATS)
#endif
