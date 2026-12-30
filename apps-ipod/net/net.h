/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player's end of the USB network link (USB Mode: Network).
 ****************************************************************************/
#ifndef NET_NET_H
#define NET_NET_H

/* Starts the thread that owns the TCP/IP stack; it sleeps until the
 * computer opens the link */
void net_init(void);

#endif
