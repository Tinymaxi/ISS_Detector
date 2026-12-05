// lwIP configuration for the ISS-Box.
//
// The box makes two kinds of request and nothing else: a 48-byte UDP exchange
// with a time server, and a plain HTTP GET that returns about 170 bytes of
// orbit data. It never listens for a connection. So this is the stack at its
// smallest sensible size — no sockets, no threads, a few kilobytes of heap.
//
// NO_SYS=1 goes with pico_cyw43_arch_lwip_poll: the stack runs only when the
// main loop calls cyw43_arch_poll(), never from an interrupt. That matters
// here more than on most boards, because the main loop also bit-bangs I2C and
// feeds two WS2812 chains, and neither forgives being interrupted for a
// millisecond of network processing.

#ifndef ISS_BOX_LWIPOPTS_H
#define ISS_BOX_LWIPOPTS_H

#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0

#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    6000
#define MEMP_NUM_TCP_SEG            16
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              16

#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    0
#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DNS                    1
#define LWIP_DHCP                   1
#define LWIP_IGMP                   0

#define TCP_MSS                     1460
#define TCP_WND                     (4 * TCP_MSS)
#define TCP_SND_BUF                 (2 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_TCP_KEEPALIVE          0

#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETIF_TX_SINGLE_PBUF   1

// The DHCP client would otherwise ARP for its own new address before using
// it, which adds seconds to every connection for a check a home network does
// not need.
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0

#define LWIP_CHKSUM_ALGORITHM       3

#define MEM_STATS                   0
#define SYS_STATS                   0
#define MEMP_STATS                  0
#define LINK_STATS                  0
#define LWIP_STATS                  0

#ifndef NDEBUG
#define LWIP_DEBUG                  1
#endif

#endif  // ISS_BOX_LWIPOPTS_H
