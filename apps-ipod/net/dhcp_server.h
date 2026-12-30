/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A DHCP server for one client on a point-to-point link.
 ****************************************************************************/
#ifndef NET_DHCP_SERVER_H
#define NET_DHCP_SERVER_H

#include "lwip/ip4_addr.h"

/* Offers `client` to whoever asks, from `server`, with `mask` and nothing
 * else: no router, no DNS server, no routes. Runs on the stack's thread. */
void dhcp_server_start(const ip4_addr_t *server, const ip4_addr_t *client,
                       const ip4_addr_t *mask);

#endif
