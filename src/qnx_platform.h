/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_QNX_PLATFORM_H
#define IG_QNX_PLATFORM_H

#include "common.h"

/* Platform layer. On QNX (__QNX__) this uses real QNX Neutrino features:
   SCHED_FIFO priority for the monitor thread, Neutrino message passing
   (ChannelCreate, ConnectAttach, MsgSend, MsgReceive) between the pump
   and the monitor, and adaptive partitioning through SchedCtl where the
   system supports it. On other POSIX hosts the same calls fall back to
   pthreads and socketpair, so the same sources build and test on Linux.
   Nothing here is claimed on QNX unless the QNX build actually ran. */

uint64_t ig_monotonic_ns(void);
int ig_platform_set_monitor_priority(void);

/* Ask QNX to place the calling thread in an adaptive partition with the
   given CPU budget in percent. Returns 0 on success, -1 when adaptive
   partitioning is not available (for example on a Linux host, or when the
   caller lacks permission). A -1 is not an error for the caller; the
   monitor still runs at SCHED_FIFO priority. */
int ig_platform_adaptive_partition(const char *name, unsigned int budget_percent);

typedef struct ig_channel ig_channel_t;
ig_channel_t *ig_channel_create(void);
int ig_channel_send(ig_channel_t *ch, const void *msg, size_t len);
int ig_channel_recv(ig_channel_t *ch, void *buf, size_t len);
void ig_channel_destroy(ig_channel_t *ch);

#endif
