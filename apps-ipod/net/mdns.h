/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * An mDNS responder that answers for podbox.local.
 ****************************************************************************/
#ifndef NET_MDNS_H
#define NET_MDNS_H

#include "lwip/ip4_addr.h"

/* Answers A queries for podbox.local with `self`. Runs on the stack's
 * thread. */
void mdns_start(const ip4_addr_t *self);

#endif
