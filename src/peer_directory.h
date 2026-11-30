/* Directory facts used by the cartridge adapter. No pointers into mutable chat state. */
#ifndef OUIJA_PEER_DIRECTORY_H
#define OUIJA_PEER_DIRECTORY_H
#include "client_limits.h"
#define PEER_KNOWN 1
#define PEER_ONLINE 2
#define PEER_ACCEPTED 4
/* Blocked locally: its PAIR is dropped, its row stays listed for USERS > UNBLCK. */
#define PEER_BLOCKED 8
const char *peer_serial(uint8_t slot) __z88dk_fastcall;
uint8_t peer_presence(uint8_t slot) __z88dk_fastcall;
uint8_t peer_state(uint8_t slot) __z88dk_fastcall;
uint8_t peer_local_state(void);
#endif
