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

/* The link's totals for the Network Log's summary as it closes, counted
 * whether the log is on or not, so a log switched on mid-session still
 * sums the whole of it. Zeroed as the link opens. */
struct net_counts {
    unsigned long answered[3];  /* 1xx-3xx, 4xx, 5xx */
    unsigned long bytes_out;
    unsigned long busy;         /* refused at once: every connection in use */
    unsigned long send_full;    /* TCP's send queue full, the rest left */
    unsigned long rx_dropped;   /* frames in the stack did not take */
    unsigned long tx_dropped;   /* frames out the driver had no room for */
    int conns, conns_peak;
};
extern struct net_counts net_counts;

#endif
