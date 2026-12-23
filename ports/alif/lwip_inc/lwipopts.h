#ifndef MICROPY_INCLUDED_ALIF_LWIP_LWIPOPTS_H
#define MICROPY_INCLUDED_ALIF_LWIP_LWIPOPTS_H

#include "py/mpconfig.h"

#define LWIP_NETIF_EXT_STATUS_CALLBACK  1

#define LWIP_LOOPIF_MULTICAST           1
#define LWIP_LOOPBACK_MAX_PBUFS         8

#define LWIP_IPV6                       0

#define LWIP_RAND() se_services_rand64()

#ifndef MICROPY_HW_LWIP_LARGE_BUFFERS
#define MICROPY_HW_LWIP_LARGE_BUFFERS   (0)
#endif

#if MICROPY_HW_LWIP_LARGE_BUFFERS
// Better throughput, especially when the round-trip time is high.
#define MEM_SIZE                        (128 * 1024)
#define PBUF_POOL_SIZE                  (48)
#define TCP_WND                         (24 * TCP_MSS)
#define TCP_SND_BUF                     (32 * TCP_MSS)
#else
#define MEM_SIZE                        (64 * 1024)
#define TCP_WND                         (14 * TCP_MSS)
#define TCP_SND_BUF                     (16 * TCP_MSS)
#endif

#define TCP_MSS                         (1460)
#define TCP_OVERSIZE                    (TCP_MSS)
#define TCP_SND_QUEUELEN                (2 * (TCP_SND_BUF / TCP_MSS))
#define TCP_QUEUE_OOSEQ                 (1)
#define MEMP_NUM_TCP_SEG                (2 * TCP_SND_QUEUELEN)

// Retry DHCP after 0.5s, then 1s, 2s, etc.  The default is to start at 2s, but over WiFi the
// first packet after connecting is often lost.  To change this lwIP requires all of the DHCP
// timeouts to be defined; the others are the same as the defaults in lwIP's dhcp.c.
#define DHCP_DEFINE_CUSTOM_TIMEOUTS     1
#define DHCP_REQUEST_BACKOFF_SEQUENCE(tries) (u16_t)((tries) < 8 ? 250 << (tries) : 60000)
#define SET_TIMEOUT_FROM_OFFERED(result, offered, min, max) do { \
  u32_t timeout = (offered + DHCP_COARSE_TIMER_SECS / 2) / DHCP_COARSE_TIMER_SECS;  \
  if (timeout > max) {    \
    timeout = max;        \
  }                       \
  if (timeout == min) {   \
    timeout = 1;          \
  } \
  result = (dhcp_timeout_t)timeout; \
} while(0)

#define DHCP_SET_TIMEOUT_FROM_OFFERED_T0_LEASE(res, dhcp)  SET_TIMEOUT_FROM_OFFERED(res, (dhcp)->offered_t0_lease, 0, 0xffff)
#define DHCP_SET_TIMEOUT_FROM_OFFERED_T1_RENEW(res, dhcp)  SET_TIMEOUT_FROM_OFFERED(res, (dhcp)->offered_t1_renew, 0, 0xffff)
#define DHCP_SET_TIMEOUT_FROM_OFFERED_T2_REBIND(res, dhcp) SET_TIMEOUT_FROM_OFFERED(res, (dhcp)->offered_t2_rebind, 0, 0xffff)

#define DHCP_NEXT_TIMEOUT_THRESHOLD ((60 + DHCP_COARSE_TIMER_SECS / 2) / DHCP_COARSE_TIMER_SECS)

// Include common lwIP configuration.
#include "extmod/lwip-include/lwipopts_common.h"

uint64_t se_services_rand64(void);

#endif // MICROPY_INCLUDED_ALIF_LWIP_LWIPOPTS_H
