/* Memoria: the cartridge SRAM regions and their sizes, seen through the Page B window. A region
   is a reserved 4 KB page (its MEMORY_x number indexes memory_pages) and, where two share one,
   the offset MEMORY_x_AT inside it. Owners size their region from client_limits.h; memory.c
   checks that each page holds its regions. The cartridge hands out 20 pages: the client needs 18
   at start and leaves two to the ROM. GPL-2.0-only. */
#ifndef OUIJA_MEMORY_MAP_H
#define OUIJA_MEMORY_MAP_H
#include "client_limits.h"
#include "messages.h"

#define MEMORY_PAGE_BYTES 4096u
#define MEMORY_WINDOW 0x2000u /* Page B, while the cartridge is paged in */
#define MEMORY_OWNER 0x4Fu    /* RESERVEPAGE owner tag: 'O' */

/* Spectrum RAM between the BASIC loader and the origin, free once the loader has run. A buffer
   placed here is in neither the TAP nor the BSS and starts with unknown contents.
   tools/cold.py checks both ends against the loader it writes. */
#define LOW_RAM_SCRATCH 0x5DC0u /* Persistencia's scratch for the saved lists: history.c */
#define LOW_RAM_ROW 0x5FCAu     /* Persistencia: the history row last read, HISTORY_LINE_BYTES */
#define LOW_RAM_END 0x6000u     /* the origin: -zorg in tools/build.py */
/* The printer buffer: the 48K ROM writes it only for LPRINT and COPY, which the client never runs. */
#define LOW_RAM_DRAFT 0x5B00u   /* Conversaciones: the draft being edited, TEXT_MAX + 1 bytes */
#define LOW_RAM_PENDING 0x5B79u /* Conversaciones: the text awaiting its ACK, TEXT_MAX + 1 bytes */
#define LOW_RAM_PRINTER_END 0x5C00u

/* Contactos: per slot, the binary serial then the name and its NUL. */
#define MEMORY_DIRECTORY 0
#define MEMORY_CONTACT_BYTES 21u
#define MEMORY_DIRECTORY_BYTES (MAX_CONTACTS * MEMORY_CONTACT_BYTES)
/* Conversaciones: per chat, the draft and its NUL, after the assets in their page. */
#define MEMORY_DRAFTS MEMORY_ASSETS
#define MEMORY_DRAFTS_AT MEMORY_ASSETS_BYTES
#define MEMORY_DRAFT_BYTES (TEXT_MAX + 1u)
#define MEMORY_DRAFTS_BYTES (MAX_CHATS * MEMORY_DRAFT_BYTES)
/* Persistencia: the favourite list, then the blocked list, each as its file holds it, after
   the directory in its page. */
#define MEMORY_LISTS MEMORY_DIRECTORY
#define MEMORY_LISTS_AT MEMORY_DIRECTORY_BYTES
#define MEMORY_LISTS_BYTES (2u * SAVED_LIST_BYTES)
#define MEMORY_FRIEND_NAMES_AT (MEMORY_LISTS_AT + MEMORY_LISTS_BYTES)
#define MEMORY_FRIEND_NAMES_BYTES (SAVED_LIMIT * 13u)
/* Cold data, written once at boot: the notice catalogue (messages.h).
   A separate assets page (MEMORY_ASSETS) holds the frame, four themes,
   and menu strip, and regions 3..5 hold the code overlays. memory_boot copies the catalogue
   from its temporary RAM page above the BSS, leaving the loading screen visible. */
#define MEMORY_COLD 1
#define MEMORY_CATALOG_BYTES (MESSAGE_COUNT * MESSAGE_BYTES)
#define MEMORY_ASSETS 2
#define MEMORY_FRAME_AT 0u
#define MEMORY_FRAME_SLOT 560u
#define MEMORY_THEMES_AT (MEMORY_FRAME_AT + MEMORY_FRAME_SLOT)
#define MEMORY_THEME_SLOT 76u
/* The taboption strip, raw: four label scanlines of 30 cells, then the reference rail's 32
   attributes. */
#define MEMORY_MENU_AT (MEMORY_THEMES_AT + 4u * MEMORY_THEME_SLOT)
#define MEMORY_MENU_BYTES 152u
#define MEMORY_ASSETS_BYTES (MEMORY_MENU_AT + MEMORY_MENU_BYTES)
#define MEMORY_OVL_FIRST 3
#define MEMORY_OVL_COUNT 3
#define OVL_MATCH 0
#define OVL_SAVED 1
#define OVL_PANELS 2
#define OVERLAY_SLOT_BYTES 3840u /* in its page, the overlay's length follows as a word: tools/cold.py */
#define OVL_MATCH_BSS_BYTES 768u
#define MEMORY_STACK_FLOOR 0xFE00u
#define MEMORY_COLD_LOAD (MEMORY_STACK_FLOOR - MEMORY_CATALOG_BYTES)
#define MEMORY_REGIONS (MEMORY_OVL_FIRST + MEMORY_OVL_COUNT)
/* Then one page per chat for its history: HISTORY_ROWS records of HISTORY_ROW_BYTES. */
#define MEMORY_HISTORY MEMORY_REGIONS
#define MEMORY_TOTAL_REGIONS (MEMORY_REGIONS + MAX_CHATS)
#endif
