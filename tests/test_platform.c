/* Sangeeta Sinha | VigilAI Solutions LLC */
#define _POSIX_C_SOURCE 200809L

#include "test.h"
#include "qnx_platform.h"

#include <pthread.h>
#include <string.h>
#include <time.h>

static ig_channel_t *g_ch = NULL;
static const char g_msg[] = "infusionguard-ping";
static int g_sender_rc = -1;

static void *sender_thread(void *arg)
{
    (void)arg;
    g_sender_rc = ig_channel_send(g_ch, g_msg, sizeof(g_msg));
    return NULL;
}

int main(void)
{
    uint64_t t1, t2;
    int rc;
    char buf[64];
    pthread_t sender;

    /* Monotonic clock moves forward. */
    t1 = ig_monotonic_ns();
    {
        struct timespec sleep_ts;
        sleep_ts.tv_sec = 0;
        sleep_ts.tv_nsec = 2000000;
        nanosleep(&sleep_ts, NULL);
    }
    t2 = ig_monotonic_ns();
    IG_CHECK(t2 > t1);
    IG_CHECK(t1 != 0);

    /* Priority: 0 or -1 are both fine. -1 means "run at normal priority". */
    rc = ig_platform_set_monitor_priority();
    IG_CHECK(rc == 0 || rc == -1);
#ifdef __QNX__
    printf("set_monitor_priority returned %d\n", rc);
#else
    printf("set_monitor_priority returned %d (Linux: -1 means no realtime privilege)\n", rc);
#endif

    /* Adaptive partition: 0 or -1 are both fine. On Linux it is -1. */
    rc = ig_platform_adaptive_partition("infusionguard", 20);
    IG_CHECK(rc == 0 || rc == -1);
#ifndef __QNX__
    IG_CHECK(rc == -1);
#endif
    printf("adaptive_partition returned %d\n", rc);

    /* Channel round trip. The sender runs on its own thread because a
       QNX MsgSend blocks until the receiver replies. */
    g_ch = ig_channel_create();
    IG_CHECK(g_ch != NULL);
    if (g_ch != NULL) {
        memset(buf, 0, sizeof(buf));
        if (pthread_create(&sender, NULL, sender_thread, NULL) == 0) {
            rc = ig_channel_recv(g_ch, buf, sizeof(buf));
            IG_CHECK(rc == (int)sizeof(g_msg));
            IG_CHECK(memcmp(buf, g_msg, sizeof(g_msg)) == 0);
            pthread_join(sender, NULL);
            IG_CHECK(g_sender_rc == (int)sizeof(g_msg));
        } else {
            IG_CHECK(0);
        }
        ig_channel_destroy(g_ch);
        g_ch = NULL;
    }

    /* Bad arguments fail cleanly. */
    IG_CHECK(ig_channel_send(NULL, g_msg, sizeof(g_msg)) == -1);
    IG_CHECK(ig_channel_recv(NULL, buf, sizeof(buf)) == -1);
    ig_channel_destroy(NULL);

    return ig_test_finish("test_platform");
}
