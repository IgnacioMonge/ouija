/* The notice catalogue. Its texts live in the cartridge SRAM page MEMORY_COLD, not in the
   resident image: tools/cold.py writes them, one MESSAGE_BYTES record each in this order, into
   the TAP block the loader puts on the screen, and memory_boot copies that block to SRAM.
   MSG(NAME) is a small reference, never a RAM address; memory_text and view_text turn it into
   the text. A text a resident caller needs without the cartridge stays a literal. GPL-2.0-only. */
#ifndef OUIJA_MESSAGES_H
#define OUIJA_MESSAGES_H
#include <stdint.h>

#define MESSAGE_BYTES 37u   /* the 36-column notice and its NUL */
/* Idle hints end at the right edge of the 36-column notification strip. */
#define OUIJA_MESSAGES(X) \
    X(BLOCKS_UNSAVED, "Blocks not saved") \
    X(SAVING_BLOCKS, "Saving block list...") \
    X(BLOCKED, "Blocked (USER > UNBLCK)") \
    X(CHATS_FULL, "16 chats open: USER > CLOSE one") \
    X(RENEW, "Reconnect to renew the session") \
    X(HISTORY_SAVE, "Could not save history") \
    X(HISTORY_UPDATE, "Could not update history") \
    X(WAIT_ACK, "Wait for the previous ACK") \
    X(PARTIAL, "Partial receive; wait or reconnect") \
    X(SEND_FAILED, "Send failed; draft kept") \
    X(NO_ACK, "No ACK; check before resending") \
    X(LISTS_UNREADABLE, "Saved lists unreadable; retry ONLINE") \
    X(NO_HISTORY, "Cannot open the XFS history") \
    X(REQUEST_EXPIRED, "'s request expired") \
    X(MESSAGE_FROM, "New message from ") \
    X(REQUEST_SENT, "Chat request sent") \
    X(REQUEST_NOT_SENT, "Chat request not sent") \
    X(ACCEPTED_YOURS, " accepted your request") \
    X(LIST_UNCHANGED, "Saved list not changed") \
    X(LIST_UNVERIFIED, "List unverified. Reconnect to edit") \
    X(FRIEND_REMOVED, "Friend removed") \
    X(UNBLOCKED, "Contact unblocked") \
    X(ACCEPTED, "Accepted") \
    X(REJECTED, "Request rejected") \
    X(OFFLINE_DRAFT, "Contact offline; draft kept") \
    X(ACK_FIRST, "Wait for the ACK first") \
    X(SESSION_CLOSED, "Session closed") \
    X(FAVOURITES_UNSAVED, "Favourites not saved") \
    X(FAVOURITES_ONLY, "Favourites only") \
    X(ALL_CONTACTS, "All contacts") \
    X(ABOUT, "OUI-JA!  M. Ignacio Monge  GPL-2.0") \
    X(HELP_1, "HELP 1/3: EDIT menu; ENTER chat/send") \
    X(HELP_2, "HELP 2/3: CS+6/7 peers; CS+5/8 edit") \
    X(HELP_3, "HELP 3/3: CS+3/4 scroll; SS+E live") \
    X(MATCH_DOWN, "MATCH unavailable; retrying") \
    X(MATCH_SELF, "MATCH returned this device") \
    X(LIST_FULL, "Contact list full") \
    X(NO_STUN, "No STUN reply; retrying") \
    X(NO_MATCH, "No MATCH reply; retrying") \
    X(NOT_AVAILABLE, " is not available") \
    X(REJECTED_YOURS, " rejected your request") \
    X(NO_ANSWER, " did not answer") \
    X(PEER_BUSY, "Contact busy; draft kept") \
    X(SOCKET_LOST, "UDP socket lost; use STATUS > ONLINE") \
    X(NO_IDENTITY, "Firmware has no MATCH identity") \
    X(NO_UDP, "Cannot start UDP STUN") \
    X(ASK, "Y/N") \
    X(HISTORY_MISSING, "  History unavailable") \
    X(SAVED_FRIENDS, "  Saved friends") \
    X(SAVED_BLOCKED, "  Saved blocked contacts") \
    X(SAVED_EMPTY, "  No saved entries") \
    X(SAVED_UNAVAILABLE, "  List unavailable; reconnect") \
    X(SAVED_KEYS_FRIENDS, "  CS+6/7: select  ENTER: remove") \
    X(SAVED_KEYS_BLOCKED, "  CS+6/7: select  ENTER: unblock") \
    X(SAVED_TAB_BLOCKED, "  TAB: blocked contacts") \
    X(SAVED_TAB_FRIENDS, "  TAB: friends") \
    X(SAVED_BREAK, "  BREAK: return to chat") \
    X(BOOT_NO_CART, "No Spectranext. Press ENTER to retry") \
    X(BOOT_NO_SRAM, "No free SRAM. Press ENTER to retry") \
    X(MENU_CONTACT_GONE, "Contact left. Action cancelled") \
    X(WELCOME_TITLE, "o OUI-JA!") \
    X(WELCOME_PRODUCT, "    Spectranext Messenger") \
    X(WELCOME_COPYRIGHT, "    (C) 2026 M. Ignacio Monge Garcia") \
    X(WELCOME_CHECK, "    1/3  Checking identity and lists") \
    X(WELCOME_ADDRESS, "    2/3  Finding public address") \
    X(WELCOME_JOIN, "    3/3  Joining the lobby") \
    X(WELCOME_RETRY, "    Retrying lobby connection") \
    X(IDLE_OFFLINE, "    Offline. STATUS > ONLINE retries") \
    X(IDLE_WAIT, "         Connecting. EDIT opens menu") \
    X(IDLE_EMPTY, "        Lobby ready. EDIT opens menu") \
    X(IDLE_LOBBY, "      CS+6/7 select. EDIT opens menu") \
    X(IDLE_CHAT, "         ENTER sends. BREAK contacts") \
    X(IDLE_SELECT, "     CS+6/7 select. ENTER opens chat") \
    X(HEADER_PRESENCE, "  ONLINE    AWAY    BUSY OFFLINE") \
    X(HEADER_PROGRESS, "CHECKINGADDRESS JOINING RETRYING")

#define MESSAGE_ID(name, text) MESSAGE_##name,
enum { OUIJA_MESSAGES(MESSAGE_ID) MESSAGE_COUNT };
#undef MESSAGE_ID
/* References run from 1, so a null pointer is never one. */
#define MSG(name) ((const char *)(uintptr_t)(MESSAGE_##name + 1u))
/* One of two references; SDCC drops const from a ?: between two casts. */
#define MSG_IF(c, yes, no) ((const char *)(uintptr_t)((c) ? MESSAGE_##yes + 1u : MESSAGE_##no + 1u))
#define MESSAGE_REFERENCE_END 256u
#endif
