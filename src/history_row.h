/* History row format: written by Conversaciones, drawn by UX, stored opaque. GPL-2.0-only. */
#ifndef OUIJA_HISTORY_ROW_H
#define OUIJA_HISTORY_ROW_H
#include "client_limits.h"

/* Byte 0 is the kind and byte 1 a space; the text follows. A first row starts a message
   and carries its sender's label, a continuation does not. */
#define ROW_IN_FIRST '>'
#define ROW_IN_NEXT 'i'
#define ROW_OUT_PENDING '?'
#define ROW_OUT_ACKED '+'
#define ROW_OUT_FAILED '!'
#define ROW_OUT_NEXT 'o'
#define ROW_TEXT 2u
/* A first row shares ROW_FIRST_CELLS between the label and the text: a peer's name, cut to
   ROW_LABEL_MAX, or ROW_SELF for this client's own messages. */
#define ROW_FIRST_CELLS 38u
#define ROW_LABEL_MAX 12u
#define ROW_SELF "YOU"
#define ROW_SELF_CELLS (ROW_FIRST_CELLS - (sizeof ROW_SELF - 1u))
#endif
