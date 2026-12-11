/* Sangeeta Sinha | VigilAI Solutions LLC */
#define _POSIX_C_SOURCE 200809L

#include "qnx_platform.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __QNX__
#include <sys/neutrino.h>
/* QNX SDP 8.0 no longer ships the adaptive partitioning scheduler, so the
   APS header is only used when the SDK still provides it. */
#if defined(__has_include)
#if __has_include(<sys/sched_aps.h>)
#include <sys/sched_aps.h>
#define IG_HAVE_APS 1
#endif
#endif
#include <sys/types.h>
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

/* Monitor thread priority. QNX priorities run 1 to 255; 63 is a high
   real-time priority that a normal user can set. On Linux SCHED_FIFO
   priorities run 1 to 99. */
#define IG_MONITOR_PRIO_QNX 63
#define IG_MONITOR_PRIO_LINUX 80

uint64_t ig_monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

int ig_platform_set_monitor_priority(void)
{
    struct sched_param param;
    int policy = SCHED_FIFO;
    int prio;

#ifdef __QNX__
    prio = IG_MONITOR_PRIO_QNX;
#else
    prio = IG_MONITOR_PRIO_LINUX;
#endif

    memset(&param, 0, sizeof(param));
    param.sched_priority = prio;
    if (pthread_setschedparam(pthread_self(), policy, &param) != 0) {
        return -1;
    }
    return 0;
}

int ig_platform_adaptive_partition(const char *name, unsigned int budget_percent)
{
#if defined(__QNX__) && defined(IG_HAVE_APS)
    struct sched_aps_create create;
    struct sched_aps_join join;

    if (name == NULL || name[0] == '\0') {
        return -1;
    }
    if (budget_percent == 0 || budget_percent > 100) {
        return -1;
    }

    /* Try to join a partition with this name first. If none exists,
       create one with the requested budget and join it. */
    memset(&join, 0, sizeof(join));
    join.name = (char *)name;
    join.id = -1;
    if (SchedCtl(SCHED_APS_JOIN_PARTITION, &join, sizeof(join)) == 0) {
        return 0;
    }

    memset(&create, 0, sizeof(create));
    create.name = (char *)name;
    create.budget_percent = (uint8_t)budget_percent;
    create.critical_budget_ms = 0;
    create.max_budget_percent = (uint8_t)budget_percent;
    if (SchedCtl(SCHED_APS_CREATE_PARTITION, &create, sizeof(create)) != 0) {
        return -1;
    }

    memset(&join, 0, sizeof(join));
    join.name = (char *)name;
    join.id = -1;
    if (SchedCtl(SCHED_APS_JOIN_PARTITION, &join, sizeof(join)) != 0) {
        return -1;
    }
    return 0;
#else
    (void)name;
    (void)budget_percent;
    /* No adaptive partitioning here: a Linux host, or QNX 8.0 without APS. */
    return -1;
#endif
}

struct ig_channel {
#ifdef __QNX__
    int chid;
    int coid;
#else
    int fd[2];
#endif
};

ig_channel_t *ig_channel_create(void)
{
    ig_channel_t *ch = (ig_channel_t *)calloc(1, sizeof(*ch));
    if (ch == NULL) {
        return NULL;
    }

#ifdef __QNX__
    ch->chid = ChannelCreate(0);
    if (ch->chid == -1) {
        free(ch);
        return NULL;
    }
    ch->coid = ConnectAttach(0, 0, ch->chid, _NTO_SIDE_CHANNEL, 0);
    if (ch->coid == -1) {
        ChannelDestroy(ch->chid);
        free(ch);
        return NULL;
    }
#else
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ch->fd) != 0) {
        free(ch);
        return NULL;
    }
#endif
    return ch;
}

int ig_channel_send(ig_channel_t *ch, const void *msg, size_t len)
{
    if (ch == NULL || msg == NULL) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }

#ifdef __QNX__
    {
        unsigned char ack = 0;
        int rc = MsgSend(ch->coid, msg, len, &ack, sizeof(ack));
        if (rc == -1) {
            return -1;
        }
        return (int)len;
    }
#else
    {
        const unsigned char *p = (const unsigned char *)msg;
        size_t sent = 0;
        while (sent < len) {
            ssize_t n = write(ch->fd[0], p + sent, len - sent);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return -1;
            }
            if (n == 0) {
                return -1;
            }
            sent += (size_t)n;
        }
        return (int)sent;
    }
#endif
}

int ig_channel_recv(ig_channel_t *ch, void *buf, size_t len)
{
    if (ch == NULL || buf == NULL) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }

#ifdef __QNX__
    {
        struct _msg_info info;
        unsigned char ack = 0;
        int rcvid = MsgReceive(ch->chid, buf, len, &info);
        if (rcvid == -1) {
            return -1;
        }
        /* Reply so the sender unblocks. The reply carries one ack byte. */
        MsgReply(rcvid, EOK, &ack, sizeof(ack));
        return (int)info.msglen;
    }
#else
    {
        ssize_t n;
        do {
            n = read(ch->fd[1], buf, len);
        } while (n < 0 && errno == EINTR);
        if (n < 0) {
            return -1;
        }
        return (int)n;
    }
#endif
}

void ig_channel_destroy(ig_channel_t *ch)
{
    if (ch == NULL) {
        return;
    }
#ifdef __QNX__
    if (ch->coid != -1) {
        ConnectDetach(ch->coid);
    }
    if (ch->chid != -1) {
        ChannelDestroy(ch->chid);
    }
#else
    close(ch->fd[0]);
    close(ch->fd[1]);
#endif
    free(ch);
}
