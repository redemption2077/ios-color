/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PEACH_NET_H
#define PEACH_NET_H
#include "PeachControl.h"
#include "PeachStation.h"
#ifdef KERNEL
#include <libkern/libkern.h>
#else
#include <string.h>
#endif

/* Worker-owned, reset on every association. An idle access point is healthy
 * until several actual unicast completions fail. A queued packet, an ioctl
 * or a firmware statistics reply says nothing about reachability. */
typedef struct {
    uint64_t seen_us, retry_us, acked, received, dropped;
    unsigned misses, pending, slot;
    uint32_t cookie;
} PeachLinkWatch;
enum { PeachLinkWait, PeachLinkProbe, PeachLinkLost };

static inline unsigned
peach_link_check(PeachLinkWatch *w, const PeachTx *tx, uint64_t received, uint64_t us, unsigned idle_s)
{
    if (!w->seen_us || w->acked != tx->acked || w->received != received || us < w->seen_us) {
        *w = (PeachLinkWatch){ .seen_us = us, .acked = tx->acked, .received = received };
        return PeachLinkWait;
    }
    if (!idle_s) {
        w->pending = w->misses = 0;
        return PeachLinkWait;
    }
    if (w->pending) {
        if (tx->owned[w->slot] && tx->cookies[w->slot] == w->cookie) return PeachLinkWait;
        w->pending = 0;
        if (tx->dropped != w->dropped && ++w->misses >= 3) return PeachLinkLost;
    }
    return us - w->seen_us >= idle_s * 1000000ull && us >= w->retry_us ? PeachLinkProbe : PeachLinkWait;
}

/* Only after peach_tx_send accepted a probe. The existing TX poller owns
 * DMA and validates the cookie before returning its slot. */
static inline void
peach_link_sent(PeachLinkWatch *w, const PeachTx *tx, uint64_t us)
{
    w->slot = (tx->next - 1) & (PEACH_TX_BUFFERS - 1);
    w->cookie = tx->cookies[w->slot];
    w->dropped = tx->dropped;
    w->retry_us = us + 2000000ull;
    w->pending = 1;
}

/* A passive sweep can miss the home channel while the associated peer is
 * still exchanging data. Include that peer, with its original beacon and
 * observation time. Never synthesize a security element or merge by SSID. */
static inline unsigned
peach_scan_include_peer(PeachWmiBss *list, unsigned count, const PeachWmiBss *peer, uint64_t now)
{
    if (count >= PEACH_WMI_BSS_ENTRIES || !peer->seen_us || now < peer->seen_us ||
        now - peer->seen_us >= 10000000ull || !peer->ssid_bytes || peer->ies_truncated)
        return count;
    for (unsigned i = 0; i < count; i++)
        if (!memcmp(list[i].bssid, peer->bssid, sizeof(peer->bssid))) return count;
    list[count] = *peer;
    return count + 1;
}

typedef struct {
    unsigned action;
    PeachControlJoinData join;
    unsigned passphrase_bytes;
    unsigned char passphrase[63];
} PeachNetRequest;
typedef struct {
    unsigned state, result, security, powered;
    int error;
    uint32_t country;
    PeachWmiBss current;
} PeachNetInfo;
int peach_net_init(void);
int peach_net_request(const PeachNetRequest *);
int peach_net_take_request(PeachNetRequest *);
void peach_net_status(const PeachWmi *, unsigned state, int error);
void peach_net_selection(const PeachWmiBss *, unsigned security);
void peach_net_info(PeachNetInfo *);
int peach_net_bss(unsigned index, PeachWmiBss *);
unsigned peach_net_channels(PeachWmiScanChannel *, unsigned capacity);
int peach_net_attach(const unsigned char mac[6]);
void peach_net_link(unsigned up);
void peach_net_leave(void);
int peach_net_transmit(PeachTx *);
void peach_net_receive(const void *, size_t);
void peach_net_stop(int error);
/* Keep the registered interface and administrative radio state during a
 * real firmware restart. Link/data stay down until a fresh manual join. */
void peach_net_recovering(int error);
#endif
