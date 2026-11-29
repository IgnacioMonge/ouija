/* Native z88dk conventions disappear in host tests. GPL-2.0-only. */
#ifndef OUIJA_ABI_H
#define OUIJA_ABI_H
#include <stdint.h>
#define OUIJA_STATIC_ASSERT(name, cond) typedef char ouija_static_assert_##name[(cond) ? 1 : -1]
#ifdef OUIJA_HOST
#define __z88dk_fastcall
#define __z88dk_callee
#endif
#endif
