/***************************************************************************
 * lwIP's compiler and platform definitions for the player.
 *
 * Diagnostics go nowhere; a failed assertion is a bug in the stack's use
 * and panics, so it is seen rather than carried on from.
 ****************************************************************************/
#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H

#include "config.h"
#include "panic.h"

#ifdef ROCKBOX_BIG_ENDIAN
#define BYTE_ORDER BIG_ENDIAN
#else
#define BYTE_ORDER LITTLE_ENDIAN
#endif

#define LWIP_NO_CTYPE_H 1

/* The firmware's ssize_t, which lwIP otherwise declares again as an int */
#include <sys/types.h>
#include <limits.h>
#define LWIP_NO_UNISTD_H 1
#define SSIZE_MAX LONG_MAX

#define LWIP_PLATFORM_DIAG(x) do { } while(0)
#define LWIP_PLATFORM_ASSERT(x) panicf("lwIP: %s", (x))

#endif
