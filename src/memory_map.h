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
/* Cold data, written once at boot: the notice catalogue (messages.h), then the v40 frame
   compressed with ZX0. The loader puts the TAP block at MEMORY_COLD_LOAD, the screen's first
   two thirds, under black-on-black attributes; memory_boot copies the page from there. */
#define MEMORY_COLD 3
#define MEMORY_CATALOG_BYTES (MESSAGE_COUNT * MESSAGE_BYTES)
#define MEMORY_FRAME_AT MEMORY_CATALOG_BYTES
#define MEMORY_COLD_LOAD 0x4000u
#define MEMORY_REGIONS 4
#endif
