/* The notice catalogue. Its texts live in the cartridge SRAM page MEMORY_COLD, not in the
   resident image: tools/cold.py writes them, one MESSAGE_BYTES record each in this order, into
   the TAP block loaded above BSS, and memory_boot copies that block to SRAM.
   MSG(NAME) is a small reference, never a RAM address; memory_text and view_text turn it into
   the text. A text a resident caller needs without the cartridge stays a literal. GPL-2.0-only. */
#ifndef OUIJA_MESSAGES_H
#define OUIJA_MESSAGES_H
#include <stdint.h>

#define OUIJA_VERSION "1.0.0dev"
#define OUIJA_URL "github.com/IgnacioMonge/ouija"
#define ARR_UP "\x80"
#define ARR_DN "\x81"
#define ARR_LT "\x82"
#define ARR_RT "\x83"
#define MESSAGE_BYTES 37u   /* the 36-column notice and its NUL */
/* Idle hints end at the right edge of the 36-column notification strip. */
#define OUIJA_MESSAGES(X) \
    X(BLOCKS_UNSAVED, "Blocks not saved") \
    X(SAVING_BLOCKS, "Saving block list...") \
    X(BLOCKED, "Blocked (USER > UNBLCK)") \
    X(CHATS_FULL, "12 chats open: USER > CLOSE one") \
    X(RENEW, "Reconnect to renew the session") \
    X(HISTORY_SAVE, "Could not save history") \
    X(HISTORY_UPDATE, "Could not update history") \
    X(WAIT_ACK, "Wait for the previous ACK") \
    X(PARTIAL, "Partial receive; wait or reconnect") \
    X(SEND_FAILED, "Send failed; draft kept") \
    X(NO_ACK, "No ACK; check before resending") \
    X(LISTS_UNREADABLE, "Saved lists unreadable; retry ONLINE") \
    X(REQUEST_EXPIRED, "'s request expired") \
    X(MESSAGE_FROM, "New message from ") \
    X(REQUEST_SENT, "Chat request sent") \
    X(REQUEST_NOT_SENT, "Chat request not sent") \
    X(ACCEPTED_YOURS, " accepted your request") \
    X(LIST_UNCHANGED, "Saved list not changed") \
    X(LIST_UNVERIFIED, "List unverified. Reconnect to edit") \
    X(FRIEND_REMOVED, "Friend removed") \
    X(UNBLOCKED, "Contact unblocked") \
    X(ACCEPTED, "Chat request accepted") \
    X(REJECTED, "Request rejected") \
    X(OFFLINE_DRAFT, "Contact offline; draft kept") \
    X(ACK_FIRST, "Wait for the ACK first") \
    X(SESSION_CLOSED, "Session closed") \
    X(CONFIRM_DISCONNECT, "Disconnect? Y=yes, other keys cancel") \
    X(DISCONNECT_CANCELLED, "Disconnect cancelled") \
    X(FAVOURITES_UNSAVED, "Favourites not saved") \
    X(FAVOURITES_ONLY, "Favourites only") \
    X(ALL_CONTACTS, "All contacts") \
    X(ABOUT_APP, "  App Messenger for Spectranext") \
    X(ABOUT_LICENSE, "  License: GPL-2.0-only") \
    X(ABOUT_URL, OUIJA_URL) \
    X(HELP_1, "   EDIT         Open or close menu") \
    X(HELP_2, "   CS+6 / CS+7  Select or scroll") \
    X(HELP_3, "   ENTER        Open chat or send") \
    X(HELP_4, "   BREAK        Return to contacts") \
    X(HELP_5, "   CS+5 / CS+8  Cursor    CS+0 Del") \
    X(HELP_6, "   CS+ENTER     Latest message") \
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
    X(ASK, "Accept chat request? Y/N") \
    X(HISTORY_MISSING, "  History unavailable") \
    X(SAVED_FRIENDS, "  Saved friends") \
    X(SAVED_BLOCKED, "  Saved blocked contacts") \
    X(SAVED_EMPTY, "  No saved entries") \
    X(SAVED_UNAVAILABLE, "  List unavailable; reconnect") \
    X(SAVED_KEYS_FRIENDS, ARR_UP ARR_DN " SELECT   ENTER REMOVE") \
    X(SAVED_KEYS_BLOCKED, ARR_UP ARR_DN " SELECT   ENTER UNBLOCK") \
    X(SAVED_TAB_BLOCKED, ARR_LT " SOUNDS   " ARR_RT " BLOCKED  BREAK: CHAT") \
    X(SAVED_TAB_FRIENDS, ARR_LT " FRIENDS  " ARR_RT " SETTINGS BREAK: CHAT") \
    X(SETTINGS_KEYS, ARR_UP ARR_DN " SELECT   ENTER CHANGE") \
    X(SETTINGS_TAB, ARR_LT " BLOCKED  " ARR_RT " SOUNDS   BREAK: CHAT") \
    X(SOUNDS_KEYS, ARR_UP ARR_DN " SELECT   ENTER TOGGLE") \
    X(SOUNDS_TAB, ARR_LT " SETTINGS " ARR_RT " FRIENDS  BREAK: CHAT") \
    X(SAVING_SETTINGS, "Saving settings...") \
    X(UNSAVED_SETTINGS, "Changes active. SAVE to keep them") \
    X(SETTINGS_SAVED, "Settings saved") \
    X(SETTINGS_UNSAVED, "Settings not saved") \
    X(PANEL_TAB_ABOUT, ARR_LT ARR_RT " ABOUT   BREAK: RETURN TO CHAT") \
    X(PANEL_TAB_HELP, ARR_LT ARR_RT " HELP    BREAK: RETURN TO CHAT") \
    X(BOOT_NO_CART, "No Spectranext. Press ENTER to retry") \
    X(BOOT_NO_SRAM, "No free SRAM. Power off and reload") \
    X(MENU_CONTACT_GONE, "Contact left. Action cancelled") \
    X(WELCOME_TITLE, "o OUIJA! v" OUIJA_VERSION) \
    X(WELCOME_PRODUCT, "   Spectranext Messenger") \
    X(WELCOME_COPYRIGHT, "   (C) 2026 M. Ignacio Monge Garcia") \
    X(WELCOME_CHECK, "   1/3  Checking identity and lists") \
    X(WELCOME_ADDRESS, "   2/3  Finding public address") \
    X(WELCOME_JOIN, "   3/3  Joining the lobby") \
    X(WELCOME_RETRY, "   Retrying lobby connection") \
    X(IDLE_OFFLINE, "    Offline. STATUS > ONLINE retries") \
    X(IDLE_WAIT, "         Connecting. EDIT opens menu") \
    X(IDLE_EMPTY, "        Lobby ready. EDIT opens menu") \
    X(IDLE_LOBBY, "          " ARR_UP ARR_DN " select. EDIT opens menu") \
    X(IDLE_CHAT, "         ENTER sends. BREAK contacts") \
    X(IDLE_SELECT, "         " ARR_UP ARR_DN " select. ENTER opens chat") \
    X(HEADER_PRESENCE, "  ONLINE    AWAY    BUSY OFFLINE") \
    X(OFFLINE, " is offline") \
    X(NAME_HINT, "LEAVE EMPTY TO USE CARTRIDGE NAME") \
    X(NAME_ENTER, "ENTER: SAVE   BREAK: CANCEL") \
    X(NAME_SAVED, "Name saved") \
    X(NAME_UNSAVED, "Name not saved. ENTER retries") \
    X(NAME_CANCELLED, "Name edit cancelled") \
    X(FRIEND_NAME_UNSAVED, "Favourite name not saved") \
    X(SAVE_UNVERIFIED, "Save unverified. Retry to confirm") \
    X(PEER_CLOSED, " closed the chat") \
    X(PEER_FAVORITE, " added you to favourites")

#define MESSAGE_ID(name, text) MESSAGE_##name,
enum { OUIJA_MESSAGES(MESSAGE_ID) MESSAGE_COUNT };
#undef MESSAGE_ID
/* References run from 1, so a null pointer is never one. */
#define MSG(name) ((const char *)(uintptr_t)(MESSAGE_##name + 1u))
/* One of two references; SDCC drops const from a ?: between two casts. */
#define MSG_IF(c, yes, no) ((const char *)(uintptr_t)((c) ? MESSAGE_##yes + 1u : MESSAGE_##no + 1u))
#define MESSAGE_REFERENCE_END 256u
#endif
