/* Directory facts used by the cartridge adapter. No pointers into mutable chat state. */
#ifndef OUIJA_PEER_DIRECTORY_H
#define OUIJA_PEER_DIRECTORY_H
#include "client_limits.h"
#define PEER_KNOWN 1
#define PEER_ONLINE 2
#define PEER_ACCEPTED 4
#define PEER_FAVORITE 16 /* the FAVORITE bit of contacts.c, passed through */
const char *peer_serial(uint8_t slot) __z88dk_fastcall;
uint8_t peer_presence(uint8_t slot) __z88dk_fastcall;
uint8_t peer_state(uint8_t slot) __z88dk_fastcall;
uint8_t peer_local_state(void);
/* Start a new MATCH response, including a retry of the same request. */
void peer_list_begin(void);
/* Blocked serial, listed or not: its PAIR is dropped before it can take a slot, while PEERS
   still lists it so USERS > UNBLCK can reach it. The saved block list is the record; Contacts
   mirrors it for listed rows. */
uint8_t peer_blocked(const char *serial) __z88dk_fastcall;
#endif
