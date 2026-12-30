/***************************************************************************
 * lwIP's options for the player's USB network link.
 *
 * One point-to-point Ethernet link, one thread owning the whole stack (the
 * raw API, no OS layer), IPv4 only: ARP, ICMP, UDP for DHCP and mDNS, TCP
 * for HTTP. All of lwIP's memory, pools included, comes from one heap of
 * MEM_SIZE, which the stack's owner supplies as net_lwip_heap.
 ****************************************************************************/
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#include "config.h"

#define NO_SYS                      1
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_NETCONN                0
#define LWIP_SOCKET                 0
#define LWIP_SINGLE_NETIF           1

#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    0
#define LWIP_UDP                    1
#define LWIP_TCP                    1
#define LWIP_DHCP                   0
#define LWIP_AUTOIP                 0
#define LWIP_ACD                    0
#define LWIP_IGMP                   0
#define LWIP_DNS                    0
#define IP_FORWARD                  0
#define IP_REASSEMBLY               0
#define IP_FRAG                     0
/* A DHCP request comes from 0.0.0.0, which lwIP drops as a source unless
 * the port is let through */
#define LWIP_IP_ACCEPT_UDP_PORT(port) ((port) == PP_NTOHS(67))

/* Checksums: none checked on what arrives, which USB's own CRC has
 * already checked on the one hop; those sent are made by the ARM routine
 * where there is one */
#define CHECKSUM_CHECK_IP           0
#define CHECKSUM_CHECK_UDP          0
#define CHECKSUM_CHECK_TCP          0
#define CHECKSUM_CHECK_ICMP         0
#ifdef CPU_ARM
#include "arm_chksum.h"
#define LWIP_CHKSUM                 lwip_arm_chksum
#endif

/* The heap, and the pools carved from it */
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (64 * 1024)
#define MEMP_MEM_MALLOC             1
extern unsigned char net_lwip_heap[];
#define LWIP_RAM_HEAP_POINTER       net_lwip_heap

#define MEMP_NUM_TCP_PCB            12
#define MEMP_NUM_TCP_PCB_LISTEN     2
#define MEMP_NUM_UDP_PCB            3
#define PBUF_POOL_SIZE              8

#define TCP_MSS                     1460
#define TCP_WND                     (4 * TCP_MSS)
#define TCP_SND_BUF                 (4 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * TCP_SND_BUF) / TCP_MSS)
#define LWIP_TCP_KEEPALIVE          0
/* One hop: no segment can still be on its way after a second, so a closed
 * connection's TIME_WAIT need not hold its memory for minutes */
#define TCP_MSL                     1000

#define LWIP_NETIF_STATUS_CALLBACK  0
#define LWIP_NETIF_LINK_CALLBACK    0
#define LWIP_NETIF_HOSTNAME         0
#define ETHARP_SUPPORT_STATIC_ENTRIES 0

#define LWIP_STATS                  0
#define LWIP_STATS_DISPLAY          0

/* rand() is seeded at boot; only TCP's first port and sequence use it */
#include <stdlib.h>
#define LWIP_RAND()                 ((u32_t)rand())

#endif
