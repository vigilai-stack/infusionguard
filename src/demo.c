/* Sangeeta Sinha | VigilAI Solutions LLC */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "common.h"
#include "pump.h"
#include "monitor.h"
#include "faults.h"
#include "audit.h"
#include "qnx_platform.h"
#include "http_server.h"

/* Demo settings. They match the integration test, so the demo behaves
   the way the test proves: set rate 100 mL/h, max rate 200 mL/h, check
   every 5 ms, deadline 10 ms. One tick is 1 ms of virtual time. */
#define IG_DEMO_SET_RATE 100.0
#define IG_DEMO_MAX_RATE 200.0
#define IG_DEMO_MAX_DOSE 1000.0
#define IG_DEMO_MAX_VOLUME 1000.0
#define IG_DEMO_CONCENTRATION 1.0
#define IG_DEMO_CHECK_PERIOD_US 5000u
#define IG_DEMO_DEADLINE_US 10000u
#define IG_DEMO_HEALTHY_US 10000000u
#define IG_DEMO_HOLD_US 3000000u
#define IG_DEMO_SPIKE_RATE 400.0
#define IG_DEMO_SPIKE_DURATION_US 50000u
#define IG_DEMO_RUN_HEALTHY_MS 5000
#define IG_DEMO_RUN_RESTART_PAUSE_MS 2000
#define IG_DEMO_PARTITION_NAME "infusionguard"
#define IG_DEMO_PARTITION_BUDGET 20u
#define IG_DEMO_AUDIT_TAIL 5
#define IG_DEMO_HTTP_PORT_FIRST 8080
#define IG_DEMO_HTTP_PORT_SECOND 8081

/* Channel messages. The pump thread sends one reading per tick and
   waits for the monitor's reply, which is either CONTINUE or HALT.
   That round trip is the same shape as a QNX MsgSend/MsgReceive pair. */
#define IG_MSG_READING 1u
#define IG_MSG_REPLY_CONTINUE 2u
#define IG_MSG_REPLY_HALT 3u
#define IG_MSG_STOP 4u

typedef struct {
    uint32_t type;
    uint32_t fault_kind;
    double sensor_rate;
    double actual_rate;
    double volume_ml;
    double dose_mg;
    int running;
    int sensor_ok;
    int restarted;
    uint64_t tick;
    uint64_t now_us;
    uint64_t jitter_delay_us;
    double downstream_pressure_mmhg;
    double upstream_pressure_mmhg;
} ig_demo_msg_t;

typedef struct {
    uint64_t seq;
    uint64_t when_us;
    char event[IG_AUDIT_EVENT_LEN];
    char detail[IG_AUDIT_DETAIL_LEN];
} ig_demo_audit_view_t;

/* State shared between the threads. The pump thread writes the pump
   fields, the monitor thread writes the monitor fields, the main thread
   only reads. Everything goes through the lock. */
typedef struct {
    pthread_mutex_t lock;
    double set_rate;
    double max_rate;
    double max_dose;
    double max_volume;
    double sensor_rate;
    double volume_ml;
    double dose_mg;
    int running;
    int sensor_ok;
    uint64_t tick;
    uint64_t now_us;
    char alarm[32];
    char fault[32];
    double last_latency_us;
    uint64_t last_alarm_us;
    uint64_t checks_run;
    uint64_t missed_deadlines;
    ig_demo_audit_view_t tail[IG_DEMO_AUDIT_TAIL];
    int tail_count;
    volatile int halted;
    volatile int stop;
    volatile int restart_requested;
    volatile int fast;
} ig_demo_shared_t;

typedef struct {
    double sensor_rate;
    double volume_ml;
    double dose_mg;
    int running;
    int sensor_ok;
    uint64_t tick;
    uint64_t now_us;
    char alarm[32];
    char fault[32];
    double last_latency_us;
    uint64_t last_alarm_us;
    uint64_t checks_run;
    uint64_t missed_deadlines;
    ig_demo_audit_view_t tail[IG_DEMO_AUDIT_TAIL];
    int tail_count;
    int halted;
} ig_demo_snapshot_t;

typedef struct {
    ig_demo_shared_t shared;
    ig_pump_t pump;
    ig_monitor_t monitor;
    ig_audit_t audit;
    ig_fault_t fault;
    pthread_mutex_t fault_lock;
    ig_channel_t *ch_pm;
    ig_channel_t *ch_mp;
    pthread_t pump_thread;
    pthread_t monitor_thread;
    int pump_started;
    int monitor_started;
    char root_dir[1024];
    char audit_path[1024];
    char status_path[1024];
    char status_tmp_path[1024];
    int http_port;
    int http_started;
} ig_demo_t;

static volatile sig_atomic_t g_ig_demo_sigint = 0;

static void ig_demo_sigint_handler(int sig)
{
    (void)sig;
    g_ig_demo_sigint = 1;
}

static void ig_demo_sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static void ig_demo_sleep_us(uint64_t us)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(us / 1000000u);
    ts.tv_nsec = (long)((us % 1000000u) * 1000u);
    nanosleep(&ts, NULL);
}

/* Read a whole message. A channel read can return a short count on a
   stream socket, so keep reading until the message is complete. On QNX
   a receive returns the whole message at once and the loop ends after
   the first read. */
static int ig_demo_recv_full(ig_channel_t *ch, void *buf, size_t len)
{
    unsigned char *p = (unsigned char *)buf;
    size_t got = 0;

    while (got < len) {
        int n = ig_channel_recv(ch, p + got, len - got);
        if (n <= 0) {
            return -1;
        }
        got += (size_t)n;
    }
    return (int)got;
}

static void ig_demo_snapshot(ig_demo_t *d, ig_demo_snapshot_t *s)
{
    pthread_mutex_lock(&d->shared.lock);
    s->sensor_rate = d->shared.sensor_rate;
    s->volume_ml = d->shared.volume_ml;
    s->dose_mg = d->shared.dose_mg;
    s->running = d->shared.running;
    s->sensor_ok = d->shared.sensor_ok;
    s->tick = d->shared.tick;
    s->now_us = d->shared.now_us;
    snprintf(s->alarm, sizeof s->alarm, "%s", d->shared.alarm);
    snprintf(s->fault, sizeof s->fault, "%s", d->shared.fault);
    s->last_latency_us = d->shared.last_latency_us;
    s->last_alarm_us = d->shared.last_alarm_us;
    s->checks_run = d->shared.checks_run;
    s->missed_deadlines = d->shared.missed_deadlines;
    memcpy(s->tail, d->shared.tail, sizeof s->tail);
    s->tail_count = d->shared.tail_count;
    s->halted = d->shared.halted;
    pthread_mutex_unlock(&d->shared.lock);
}

/* Re-read the audit log and keep its last entries. The log is tiny
   (one line per entry), so a full read is cheap. Called by the monitor
   thread after every alarm, and once at startup for the genesis entry. */
static void ig_demo_refresh_audit_tail(ig_demo_t *d)
{
    FILE *fp = fopen(d->audit_path, "r");
    ig_demo_audit_view_t tail[IG_DEMO_AUDIT_TAIL];
    int count = 0;
    char line[512];

    if (fp == NULL) {
        return;
    }
    while (fgets(line, sizeof line, fp) != NULL) {
        ig_demo_audit_view_t e;
        unsigned long long seq = 0;
        unsigned long long when_us = 0;
        if (sscanf(line, "%llu %llu %31s %127s", &seq, &when_us,
                   e.event, e.detail) != 4) {
            continue;
        }
        e.seq = (uint64_t)seq;
        e.when_us = (uint64_t)when_us;
        if (count < IG_DEMO_AUDIT_TAIL) {
            tail[count++] = e;
        } else {
            memmove(&tail[0], &tail[1],
                    sizeof tail[0] * (IG_DEMO_AUDIT_TAIL - 1));
            tail[IG_DEMO_AUDIT_TAIL - 1] = e;
        }
    }
    fclose(fp);

    pthread_mutex_lock(&d->shared.lock);
    memcpy(d->shared.tail, tail, sizeof d->shared.tail);
    d->shared.tail_count = count;
    pthread_mutex_unlock(&d->shared.lock);
}

/* Write run/status.json in the dashboard schema. Written to a temp file
   and renamed, so the dashboard never reads a half-written file. */
static void ig_demo_write_status(ig_demo_t *d)
{
    ig_demo_snapshot_t s;
    FILE *fp;
    int i;

    ig_demo_snapshot(d, &s);
    fp = fopen(d->status_tmp_path, "w");
    if (fp == NULL) {
        return;
    }
    fprintf(fp, "{\"alarm\":\"%s\",\"audit\":[", s.alarm);
    for (i = 0; i < s.tail_count; i++) {
        fprintf(fp, "%s{\"detail\":\"%s\",\"event\":\"%s\",\"seq\":%" PRIu64
                ",\"when_us\":%" PRIu64 "}",
                i > 0 ? "," : "",
                s.tail[i].detail, s.tail[i].event,
                s.tail[i].seq, s.tail[i].when_us);
    }
    fprintf(fp, "],\"checks_run\":%" PRIu64
            ",\"delivered_dose_mg\":%.2f"
            ",\"delivered_volume_ml\":%.4f"
            ",\"fault\":\"%s\""
            ",\"last_latency_us\":%.3f"
            ",\"max_dose_mg\":%.1f"
            ",\"max_rate_ml_per_h\":%.1f"
            ",\"max_volume_ml\":%.1f"
            ",\"missed_deadlines\":%" PRIu64
            ",\"now_us\":%" PRIu64
            ",\"rate_ml_per_h\":%.2f"
            ",\"running\":%s"
            ",\"sensor_ok\":%s"
            ",\"set_rate_ml_per_h\":%.1f"
            ",\"tick\":%" PRIu64 "}",
            s.checks_run, s.dose_mg, s.volume_ml, s.fault,
            s.last_latency_us, d->shared.max_dose, d->shared.max_rate,
            d->shared.max_volume, s.missed_deadlines, s.now_us,
            s.sensor_rate, s.running ? "true" : "false",
            s.sensor_ok ? "true" : "false", d->shared.set_rate, s.tick);
    fclose(fp);
    rename(d->status_tmp_path, d->status_path);
}

static void *ig_demo_monitor_thread(void *arg)
{
    ig_demo_t *d = (ig_demo_t *)arg;
    ig_demo_msg_t msg;
    ig_demo_msg_t reply;
    ig_pump_t snap;
    /* First check at one check period, so checks land on multiples of
       the period, the same grid the integration test uses. */
    uint64_t next_check_us = IG_DEMO_CHECK_PERIOD_US;
    int rc_prio;
    int rc_part;

    /* Platform calls, made by the monitor thread itself: the priority
       call and the partition call both act on the calling thread. */
    rc_prio = ig_platform_set_monitor_priority();
    rc_part = ig_platform_adaptive_partition(IG_DEMO_PARTITION_NAME,
                                             IG_DEMO_PARTITION_BUDGET);
    printf("monitor thread: ig_platform_set_monitor_priority returned %d\n",
           rc_prio);
    printf("monitor thread: ig_platform_adaptive_partition returned %d\n",
           rc_part);
    if (rc_prio != 0) {
        printf("monitor thread: no realtime priority on this host, "
               "monitor runs at normal priority\n");
    }
    if (rc_part != 0) {
        printf("monitor thread: no adaptive partition on this host\n");
    }
    fflush(stdout);

    for (;;) {
        ig_alarm_t alarm;

        if (ig_demo_recv_full(d->ch_pm, &msg, sizeof msg) != (int)sizeof msg) {
            break;
        }
        if (msg.type == IG_MSG_STOP) {
            break;
        }

        /* Local pump snapshot, rebuilt from each message. The monitor
           never touches the real pump. */
        memset(&snap, 0, sizeof snap);
        snap.set_rate_ml_per_h = d->shared.set_rate;
        snap.max_rate_ml_per_h = d->shared.max_rate;
        snap.max_dose_mg = d->shared.max_dose;
        snap.max_volume_ml = d->shared.max_volume;
        snap.concentration_mg_per_ml = IG_DEMO_CONCENTRATION;
        snap.delivered_volume_ml = msg.volume_ml;
        snap.delivered_dose_mg = msg.dose_mg;
        snap.actual_rate_ml_per_h = msg.actual_rate;
        snap.sensor_rate_ml_per_h = msg.sensor_rate;
        snap.running = msg.running;
        snap.sensor_ok = msg.sensor_ok;
        snap.tick = msg.tick;
        snap.now_us = msg.now_us;
        snap.downstream_pressure_mmhg = msg.downstream_pressure_mmhg;
        snap.upstream_pressure_mmhg = msg.upstream_pressure_mmhg;

        if (msg.restarted) {
            d->monitor.last_alarm = IG_ALARM_NONE;
            /* A restart is the operator acknowledgement of a latched
               occlusion or free-flow alarm. */
            ig_monitor_clear_latch(&d->monitor);
            pthread_mutex_lock(&d->shared.lock);
            d->shared.halted = 0;
            snprintf(d->shared.alarm, sizeof d->shared.alarm, "NONE");
            snprintf(d->shared.fault, sizeof d->shared.fault, "NONE");
            pthread_mutex_unlock(&d->shared.lock);
        }

        memset(&reply, 0, sizeof reply);
        reply.type = IG_MSG_REPLY_CONTINUE;

        if (msg.now_us >= next_check_us) {
            uint64_t check_us = msg.now_us + msg.jitter_delay_us;

            /* A jitter fault delays the check itself. In real-time mode
               the delay is a real sleep as well as a virtual one, so the
               monitor really is late. In fast mode only the virtual
               clock moves, which is what the deadline check reads. */
            if (!d->shared.fast && msg.jitter_delay_us > 0) {
                ig_demo_sleep_us(msg.jitter_delay_us);
            }
            alarm = ig_monitor_check(&d->monitor, &snap, check_us, &d->audit);
            next_check_us = msg.now_us + IG_DEMO_CHECK_PERIOD_US;

            pthread_mutex_lock(&d->shared.lock);
            d->shared.checks_run = d->monitor.checks_run;
            d->shared.missed_deadlines = d->monitor.missed_deadlines;
            d->shared.last_latency_us = d->monitor.last_latency_us;
            d->shared.last_alarm_us = d->monitor.last_alarm_us;
            snprintf(d->shared.alarm, sizeof d->shared.alarm, "%s",
                     ig_alarm_name(d->monitor.last_alarm));
            pthread_mutex_unlock(&d->shared.lock);

            if (alarm != IG_ALARM_NONE) {
                pthread_mutex_lock(&d->shared.lock);
                d->shared.halted = 1;
                snprintf(d->shared.fault, sizeof d->shared.fault, "%s",
                         ig_fault_name((ig_fault_kind_t)msg.fault_kind));
                pthread_mutex_unlock(&d->shared.lock);
                ig_demo_refresh_audit_tail(d);
                reply.type = IG_MSG_REPLY_HALT;
            }
        }

        if (ig_channel_send(d->ch_mp, &reply, sizeof reply) != (int)sizeof reply) {
            break;
        }
    }
    return NULL;
}

static void *ig_demo_pump_thread(void *arg)
{
    ig_demo_t *d = (ig_demo_t *)arg;
    ig_demo_msg_t msg;
    ig_demo_msg_t reply;
    int restarted = 0;

    for (;;) {
        double sensor_rate = 0.0;
        ig_fault_kind_t fault_kind = IG_FAULT_NONE;
        uint64_t jitter_delay_us = 0;
        int fault_active = 0;
        char fault_name[32];
        uint64_t tick_start_ns = 0;

        if (d->shared.stop || g_ig_demo_sigint) {
            break;
        }
        if (!d->shared.fast) {
            /* Pace the virtual clock to real time: one tick is 1 ms.
               The tick work itself takes time, so sleep only the
               remainder of the millisecond. */
            tick_start_ns = ig_monotonic_ns();
        }

        /* Restart requested by the main thread (run mode only). */
        if (d->shared.restart_requested) {
            if (!d->pump.running) {
                ig_pump_start(&d->pump);
                restarted = 1;
            }
            d->shared.restart_requested = 0;
        }

        ig_pump_tick(&d->pump, IG_TICK_US);

        pthread_mutex_lock(&d->fault_lock);
        ig_fault_apply(&d->fault, &d->pump, d->pump.now_us);
        fault_kind = d->fault.kind;
        fault_active = ig_fault_active(&d->fault, d->pump.now_us);
        jitter_delay_us = ig_fault_jitter_delay_us(&d->fault);
        snprintf(fault_name, sizeof fault_name, "%s",
                 ig_fault_name(d->fault.kind));
        pthread_mutex_unlock(&d->fault_lock);

        (void)ig_pump_read_sensor(&d->pump, &sensor_rate);

        /* Share the pump state for the status page. */
        pthread_mutex_lock(&d->shared.lock);
        d->shared.sensor_rate = sensor_rate;
        d->shared.volume_ml = d->pump.delivered_volume_ml;
        d->shared.dose_mg = d->pump.delivered_dose_mg;
        d->shared.running = d->pump.running;
        d->shared.sensor_ok = d->pump.sensor_ok;
        d->shared.tick = d->pump.tick;
        d->shared.now_us = d->pump.now_us;
        if (fault_active && !d->shared.halted) {
            snprintf(d->shared.fault, sizeof d->shared.fault, "%s", fault_name);
        }
        pthread_mutex_unlock(&d->shared.lock);

        memset(&msg, 0, sizeof msg);
        msg.type = IG_MSG_READING;
        msg.fault_kind = fault_active ? (uint32_t)fault_kind : (uint32_t)IG_FAULT_NONE;
        msg.sensor_rate = sensor_rate;
        msg.actual_rate = d->pump.actual_rate_ml_per_h;
        msg.volume_ml = d->pump.delivered_volume_ml;
        msg.dose_mg = d->pump.delivered_dose_mg;
        msg.running = d->pump.running;
        msg.sensor_ok = d->pump.sensor_ok;
        msg.restarted = restarted;
        msg.tick = d->pump.tick;
        msg.now_us = d->pump.now_us;
        msg.jitter_delay_us = jitter_delay_us;
        msg.downstream_pressure_mmhg = d->pump.downstream_pressure_mmhg;
        msg.upstream_pressure_mmhg = d->pump.upstream_pressure_mmhg;

        if (ig_channel_send(d->ch_pm, &msg, sizeof msg) != (int)sizeof msg) {
            break;
        }
        if (ig_demo_recv_full(d->ch_mp, &reply, sizeof reply) != (int)sizeof reply) {
            break;
        }
        if (reply.type == IG_MSG_REPLY_HALT) {
            /* The monitor halted its snapshot. Halt the real pump, and
               disarm the fault: clearing only restores the pump state,
               the fault window is still open, and the next tick would
               arm it again and keep alarming on the same fault. A fault
               that halted the pump is done. */
            ig_pump_halt(&d->pump);
            pthread_mutex_lock(&d->fault_lock);
            ig_fault_clear(&d->fault, &d->pump);
            d->fault.kind = IG_FAULT_NONE;
            d->fault.active = 0;
            pthread_mutex_unlock(&d->fault_lock);
            /* The fault clear restores the pre-fault rate, but the pump
               is halted, so nothing flows. Say so: rate reads zero. */
            ig_pump_set_actual_rate(&d->pump, 0.0);
            pthread_mutex_lock(&d->shared.lock);
            d->shared.running = 0;
            pthread_mutex_unlock(&d->shared.lock);
        }

        ig_demo_write_status(d);
        restarted = 0;

        if (!d->shared.fast) {
            uint64_t elapsed_ns = ig_monotonic_ns() - tick_start_ns;
            if (elapsed_ns < IG_TICK_US * 1000u) {
                ig_demo_sleep_us((IG_TICK_US * 1000u - elapsed_ns) / 1000u);
            }
        }
    }

    memset(&msg, 0, sizeof msg);
    msg.type = IG_MSG_STOP;
    ig_channel_send(d->ch_pm, &msg, sizeof msg);
    return NULL;
}

static int ig_demo_setup(ig_demo_t *d, int fast)
{
    memset(d, 0, sizeof *d);

    if (pthread_mutex_init(&d->shared.lock, NULL) != 0) {
        return -1;
    }
    if (pthread_mutex_init(&d->fault_lock, NULL) != 0) {
        pthread_mutex_destroy(&d->shared.lock);
        return -1;
    }

    d->shared.fast = fast;
    d->shared.set_rate = IG_DEMO_SET_RATE;
    d->shared.max_rate = IG_DEMO_MAX_RATE;
    d->shared.max_dose = IG_DEMO_MAX_DOSE;
    d->shared.max_volume = IG_DEMO_MAX_VOLUME;
    d->shared.sensor_rate = IG_DEMO_SET_RATE;
    d->shared.running = 1;
    d->shared.sensor_ok = 1;
    snprintf(d->shared.alarm, sizeof d->shared.alarm, "NONE");
    snprintf(d->shared.fault, sizeof d->shared.fault, "NONE");

    ig_pump_init(&d->pump, IG_DEMO_SET_RATE, IG_DEMO_MAX_RATE,
                 IG_DEMO_MAX_DOSE, IG_DEMO_MAX_VOLUME, IG_DEMO_CONCENTRATION);
    ig_pump_start(&d->pump);
    ig_monitor_init(&d->monitor, IG_DEMO_CHECK_PERIOD_US, IG_DEMO_DEADLINE_US);
    ig_fault_arm(&d->fault, IG_FAULT_NONE, 0, 0, 0.0);

    if (mkdir("run", 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "demo: cannot create run/: %s\n", strerror(errno));
        goto fail_mutex;
    }
    snprintf(d->audit_path, sizeof d->audit_path, "run/audit.log");
    snprintf(d->status_path, sizeof d->status_path, "run/status.json");
    snprintf(d->status_tmp_path, sizeof d->status_tmp_path, "run/status.json.tmp");

    if (getcwd(d->root_dir, sizeof d->root_dir) == NULL) {
        fprintf(stderr, "demo: cannot get working directory: %s\n",
                strerror(errno));
        goto fail_mutex;
    }

    /* Fresh audit log per run. Opening truncates the old log and starts
       a new chain; that is the known behaviour of the audit API. */
    if (ig_audit_open(&d->audit, d->audit_path) != 0) {
        fprintf(stderr, "demo: cannot open %s\n", d->audit_path);
        goto fail_mutex;
    }
    ig_demo_refresh_audit_tail(d);

    d->ch_pm = ig_channel_create();
    d->ch_mp = ig_channel_create();
    if (d->ch_pm == NULL || d->ch_mp == NULL) {
        fprintf(stderr, "demo: cannot create channel\n");
        goto fail_audit;
    }

    if (ig_http_start(d->root_dir, IG_DEMO_HTTP_PORT_FIRST) == 0) {
        d->http_port = IG_DEMO_HTTP_PORT_FIRST;
    } else if (ig_http_start(d->root_dir, IG_DEMO_HTTP_PORT_SECOND) == 0) {
        d->http_port = IG_DEMO_HTTP_PORT_SECOND;
    } else {
        fprintf(stderr, "demo: dashboard server could not bind port %d or %d. "
                "Is another copy of the demo already running?\n",
                IG_DEMO_HTTP_PORT_FIRST, IG_DEMO_HTTP_PORT_SECOND);
        goto fail_channels;
    }
    d->http_started = 1;
    printf("dashboard: http://127.0.0.1:%d/dashboard/index.html\n", d->http_port);
    fflush(stdout);

    if (pthread_create(&d->monitor_thread, NULL, ig_demo_monitor_thread, d) != 0) {
        fprintf(stderr, "demo: cannot start monitor thread\n");
        goto fail_http;
    }
    d->monitor_started = 1;
    if (pthread_create(&d->pump_thread, NULL, ig_demo_pump_thread, d) != 0) {
        fprintf(stderr, "demo: cannot start pump thread\n");
        goto fail_http;
    }
    d->pump_started = 1;
    return 0;

fail_http:
    if (d->http_started) {
        ig_http_stop();
    }
fail_channels:
    if (d->ch_pm != NULL) {
        ig_channel_destroy(d->ch_pm);
    }
    if (d->ch_mp != NULL) {
        ig_channel_destroy(d->ch_mp);
    }
fail_audit:
    ig_audit_close(&d->audit);
fail_mutex:
    pthread_mutex_destroy(&d->fault_lock);
    pthread_mutex_destroy(&d->shared.lock);
    return -1;
}

static void ig_demo_teardown(ig_demo_t *d)
{
    d->shared.stop = 1;
    if (d->pump_started) {
        pthread_join(d->pump_thread, NULL);
    }
    if (d->monitor_started && !d->pump_started) {
        /* No pump thread to send STOP, so close the channel to wake
           the monitor thread out of its receive. */
        ig_channel_destroy(d->ch_pm);
        d->ch_pm = NULL;
    }
    if (d->monitor_started) {
        pthread_join(d->monitor_thread, NULL);
    }
    if (d->http_started) {
        ig_http_stop();
    }
    ig_audit_close(&d->audit);
    if (d->ch_pm != NULL) {
        ig_channel_destroy(d->ch_pm);
    }
    if (d->ch_mp != NULL) {
        ig_channel_destroy(d->ch_mp);
    }
    pthread_mutex_destroy(&d->fault_lock);
    pthread_mutex_destroy(&d->shared.lock);
}

/* Arm one fault at the current virtual time. */
static void ig_demo_arm_fault(ig_demo_t *d, ig_fault_kind_t kind,
                              ig_time_us duration_us, double magnitude)
{
    ig_demo_snapshot_t s;

    ig_demo_snapshot(d, &s);
    pthread_mutex_lock(&d->fault_lock);
    ig_fault_arm(&d->fault, kind, s.now_us, duration_us, magnitude);
    pthread_mutex_unlock(&d->fault_lock);
}

/* Wait until the pump halts, or Ctrl-C. Returns 1 on halt, 0 on stop. */
static int ig_demo_wait_halt(ig_demo_t *d, int fast)
{
    for (;;) {
        if (g_ig_demo_sigint || d->shared.stop) {
            return 0;
        }
        if (d->shared.halted) {
            return 1;
        }
        ig_demo_sleep_ms(fast ? 1 : 50);
    }
}

/* Wait until the pump runs again after a restart, or Ctrl-C. */
static int ig_demo_wait_running(ig_demo_t *d)
{
    ig_demo_snapshot_t s;

    for (;;) {
        if (g_ig_demo_sigint || d->shared.stop) {
            return 0;
        }
        ig_demo_snapshot(d, &s);
        if (s.running && !s.halted) {
            return 1;
        }
        ig_demo_sleep_ms(50);
    }
}

int ig_demo_run(int fast)
{
    ig_demo_t d;
    ig_demo_snapshot_t s;
    uint64_t halt_us = 0;
    long ticks_to_halt = 0;
    int rc;

    signal(SIGINT, ig_demo_sigint_handler);
    signal(SIGPIPE, SIG_IGN);

    if (ig_demo_setup(&d, fast) != 0) {
        return 1;
    }

    /* Arm the rate spike before the threads run far: it starts after
       10 seconds of healthy running. */
    pthread_mutex_lock(&d.fault_lock);
    ig_fault_arm(&d.fault, IG_FAULT_RATE_SPIKE, IG_DEMO_HEALTHY_US,
                 IG_DEMO_SPIKE_DURATION_US, IG_DEMO_SPIKE_RATE);
    pthread_mutex_unlock(&d.fault_lock);

    printf("InfusionGuard demo%s\n",
           fast ? " (fast mode: virtual clock, no real-time waits)" : "");
    printf("pump running at %.1f mL/h (set %.1f, max %.1f)\n",
           IG_DEMO_SET_RATE, IG_DEMO_SET_RATE, IG_DEMO_MAX_RATE);
    printf("rate spike to %.1f mL/h injected at 10 s\n", IG_DEMO_SPIKE_RATE);
    fflush(stdout);

    if (!ig_demo_wait_halt(&d, fast)) {
        printf("demo stopped\n");
        ig_demo_teardown(&d);
        return 1;
    }

    ig_demo_snapshot(&d, &s);
    halt_us = s.last_alarm_us;
    ticks_to_halt = (long)((halt_us - IG_DEMO_HEALTHY_US) / IG_TICK_US);
    printf("ALARM %s, pump halted\n", s.alarm);
    printf("latency %.3f us (check start to halt, audit write not included)\n",
           s.last_latency_us);
    printf("holding the halted state for 3 s so the dashboard shows the alarm\n");
    fflush(stdout);

    for (;;) {
        if (g_ig_demo_sigint) {
            break;
        }
        ig_demo_snapshot(&d, &s);
        if (s.now_us >= halt_us + IG_DEMO_HOLD_US) {
            break;
        }
        ig_demo_sleep_ms(fast ? 1 : 50);
    }

    ig_demo_snapshot(&d, &s);
    printf("demo summary:\n");
    printf("  fault: RATE_SPIKE to %.1f mL/h at 10 s\n", IG_DEMO_SPIKE_RATE);
    printf("  alarm: %s\n", s.alarm);
    printf("  ticks from fault start to halt: %ld\n", ticks_to_halt);
    printf("  latency (check start to halt): %.3f us\n", s.last_latency_us);
    printf("  checks run: %" PRIu64 ", missed deadlines: %" PRIu64 "\n",
           s.checks_run, s.missed_deadlines);
    printf("  audit entries: %" PRIu64 "\n", d.audit.count);
    fflush(stdout);

    ig_demo_teardown(&d);

    rc = ig_audit_verify(d.audit_path);
    if (rc == 0) {
        printf("audit log %s: OK, chain valid (%" PRIu64 " entries)\n",
               d.audit_path, d.audit.count);
        return 0;
    }
    if (rc < 0) {
        printf("audit log %s: cannot verify (file missing or unreadable)\n",
               d.audit_path);
    } else {
        printf("audit log %s: FAILED, %d entries do not check out\n",
               d.audit_path, rc);
    }
    return 1;
}

int ig_demo_run_continuous(void)
{
    static const struct {
        ig_fault_kind_t kind;
        double magnitude;
        ig_time_us duration_us;
        const char *note;
    } schedule[] = {
        { IG_FAULT_SENSOR_DROPOUT, 0.0, 50000, "sensor dropout" },
        { IG_FAULT_RATE_SPIKE, 400.0, 50000, "rate spike to 400 mL/h" },
        { IG_FAULT_STUCK_SENSOR, 0.0, 100000, "stuck sensor" },
        { IG_FAULT_CLOCK_JITTER, 20000.0, 50000, "clock jitter, 20 ms check delay" },
        { IG_FAULT_OCCLUSION_DOWNSTREAM, 500.0, 100000, "downstream occlusion, 500 mmHg" },
        { IG_FAULT_OCCLUSION_UPSTREAM, -150.0, 100000, "upstream occlusion, -150 mmHg" },
        { IG_FAULT_FREE_FLOW, 60.0, 100000, "free flow, 60 mL/h over the pumped rate" },
    };
    ig_demo_t d;
    ig_demo_snapshot_t s;
    size_t i;
    int rc;

    signal(SIGINT, ig_demo_sigint_handler);
    signal(SIGPIPE, SIG_IGN);

    if (ig_demo_setup(&d, 0) != 0) {
        return 1;
    }

    printf("InfusionGuard continuous run. Ctrl-C to stop.\n");
    printf("schedule: healthy, then sensor dropout, rate spike, "
           "stuck sensor, clock jitter, downstream occlusion, upstream occlusion, "
           "free flow.\n");
    fflush(stdout);

    for (i = 0; i < sizeof schedule / sizeof schedule[0]; i++) {
        ig_demo_sleep_ms(IG_DEMO_RUN_HEALTHY_MS);
        if (g_ig_demo_sigint) {
            break;
        }
        ig_demo_arm_fault(&d, schedule[i].kind, schedule[i].duration_us,
                          schedule[i].magnitude);
        printf("injecting fault: %s\n", schedule[i].note);
        fflush(stdout);

        if (!ig_demo_wait_halt(&d, 0)) {
            break;
        }
        ig_demo_snapshot(&d, &s);
        printf("ALARM %s, latency %.3f us, pump halted\n",
               s.alarm, s.last_latency_us);
        fflush(stdout);

        ig_demo_sleep_ms(IG_DEMO_RUN_RESTART_PAUSE_MS);
        if (g_ig_demo_sigint) {
            break;
        }
        d.shared.restart_requested = 1;
        if (!ig_demo_wait_running(&d)) {
            break;
        }
        printf("pump restarted, running healthy\n");
        fflush(stdout);
    }

    if (!g_ig_demo_sigint) {
        printf("fault schedule done. Running healthy until Ctrl-C.\n");
        fflush(stdout);
    }
    while (!g_ig_demo_sigint) {
        ig_demo_sleep_ms(200);
    }
    printf("stopping\n");
    fflush(stdout);

    ig_demo_teardown(&d);

    rc = ig_audit_verify(d.audit_path);
    if (rc == 0) {
        printf("audit log %s: OK, chain valid (%" PRIu64 " entries)\n",
               d.audit_path, d.audit.count);
        return 0;
    }
    printf("audit log %s: FAILED (%d)\n", d.audit_path, rc);
    return 1;
}

int ig_demo_verify(const char *path)
{
    FILE *fp;
    char line[512];
    int entries = 0;
    int rc;

    if (path == NULL) {
        fprintf(stderr, "verify: no log file given\n");
        return 1;
    }
    rc = ig_audit_verify(path);
    fp = fopen(path, "r");
    if (fp != NULL) {
        while (fgets(line, sizeof line, fp) != NULL) {
            entries++;
        }
        fclose(fp);
    }
    if (rc == 0) {
        printf("audit log %s: OK, %d entries, hash chain valid\n", path, entries);
        return 0;
    }
    if (rc < 0) {
        printf("audit log %s: cannot verify (file missing or unreadable)\n",
               path);
        return 1;
    }
    printf("audit log %s: FAILED, %d entries do not check out\n", path, rc);
    return 1;
}
