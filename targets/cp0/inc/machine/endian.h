#pragma once
/* newlib's <machine/endian.h> on top of glibc. */
#include <endian.h>
#include <byteswap.h>
#ifndef __bswap16
#define __bswap16(x) bswap_16(x)
#endif
#ifndef __bswap32
#define __bswap32(x) bswap_32(x)
#endif
#ifndef __bswap64
#define __bswap64(x) bswap_64(x)
#endif
