/* Shared slot layout and client limits. GPL-2.0-only. */
#ifndef OUIJA_CLIENT_TYPES_H
#define OUIJA_CLIENT_TYPES_H
#include "conversation_state.h"
#include "contact_profile.h"

typedef struct {
    ContactProfile peer;
    ConversationState chat;
    char serial[17];
} Contact;

#endif
