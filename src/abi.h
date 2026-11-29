/* Native z88dk conventions disappear in host tests. GPL-2.0-only. */
#ifndef OUIJA_ABI_H
#define OUIJA_ABI_H
#include <stdint.h>
#ifdef OUIJA_HOST
#define __z88dk_fastcall
#define __z88dk_callee
#endif
#endif
