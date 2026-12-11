/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "pump.h"
#include "monitor.h"
#include "faults.h"
#include "audit.h"

#define IG_CHECK_PERIOD_US 5000
#define IG_DEADLINE_US 10000
#define IG_FAULT_START_US 500000
#define IG_MAX_TICKS 2000

typedef struct {
    const char *tag;
    ig_fault_kind_t kind;
    double magnitude;
    ig_time_us duration_us;
    ig_alarm_t expected_alarm;
    int run_ticks;
} ig_case_t;

static int run_case(const ig_case_t *c)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_fault_t f;
    ig_audit_t a;
    char path[64];
    ig_time_us now_us, next_check_us, check_us;
    ig_alarm_t alarm;
    int tick, halted = 0;
    long ticks_to_halt = -1;
    double latency_us = 0.0;
    const char *detected;

    ig_pump_init(&p, 100.0, 200.0, 1000.0, 1000.0, 1.0);
    ig_pump_start(&p);
    ig_monitor_init(&m, IG_CHECK_PERIOD_US, IG_DEADLINE_US);
    snprintf(path, sizeof path, "/tmp/ig_audit_%s.log", c->tag);
    IG_CHECK(ig_audit_open(&a, path) == 0);
    ig_fault_arm(&f, c->kind, IG_FAULT_START_US, c->duration_us, c->magnitude);

    next_check_us = 0;
    for (tick = 0; tick < c->run_ticks; tick++) {
        now_us = (ig_time_us)tick * IG_TICK_US;
        ig_pump_tick(&p, IG_TICK_US);
        ig_fault_apply(&f, &p, now_us);
        if (now_us >= next_check_us) {
            check_us = now_us + ig_fault_jitter_delay_us(&f);
            alarm = ig_monitor_check(&m, &p, check_us, &a);
            next_check_us = now_us + IG_CHECK_PERIOD_US;
            if (alarm != IG_ALARM_NONE) {
                halted = 1;
                ticks_to_halt = (long)((check_us - IG_FAULT_START_US) / IG_TICK_US);
                latency_us = m.last_latency_us;
                break;
            }
        }
    }

    detected = (c->kind == IG_FAULT_NONE) ? "n/a" : (halted ? "yes" : "no");
    if (c->kind == IG_FAULT_NONE) {
        printf("%s | fault=%s | detected=%s | alarm=%s | ticks_to_halt=- | latency_us=- | audit_entries=%llu | pump_running=%s\n",
               c->tag, ig_fault_name(c->kind), detected, ig_alarm_name(m.last_alarm),
               (unsigned long long)a.count, p.running ? "yes" : "no");
    } else {
        printf("%s | fault=%s | detected=%s | alarm=%s | ticks_to_halt=%ld | latency_us=%.3f | audit_entries=%llu | pump_running=%s\n",
               c->tag, ig_fault_name(c->kind), detected, ig_alarm_name(m.last_alarm),
               ticks_to_halt, latency_us,
               (unsigned long long)a.count, p.running ? "yes" : "no");
    }

    if (c->kind == IG_FAULT_NONE) {
        IG_CHECK_MSG(m.alarms_raised == 0, "%s: healthy run raised alarms", c->tag);
        IG_CHECK_MSG(m.last_alarm == IG_ALARM_NONE, "%s: healthy run alarm", c->tag);
        IG_CHECK_MSG(p.running == 1, "%s: healthy pump stopped", c->tag);
    } else {
        IG_CHECK_MSG(halted, "%s: fault not detected", c->tag);
        IG_CHECK_MSG(m.last_alarm == c->expected_alarm, "%s: wrong alarm", c->tag);
        IG_CHECK_MSG(p.running == 0, "%s: pump not halted", c->tag);
        IG_CHECK_MSG(a.count >= 2, "%s: alarm missing from audit log", c->tag);
    }
    IG_CHECK_MSG(ig_audit_verify(path) == 0, "%s: audit chain failed", c->tag);
    ig_audit_close(&a);
    return halted;
}

int main(void)
{
    static const ig_case_t cases[] = {
        { "healthy", IG_FAULT_NONE, 0.0, 0, IG_ALARM_NONE, 1000 },
        { "dropout", IG_FAULT_SENSOR_DROPOUT, 0.0, 50000, IG_ALARM_SENSOR_DROPOUT, IG_MAX_TICKS },
        { "spike", IG_FAULT_RATE_SPIKE, 400.0, 50000, IG_ALARM_RATE_HIGH, IG_MAX_TICKS },
        { "stuck", IG_FAULT_STUCK_SENSOR, 0.0, 100000, IG_ALARM_SENSOR_STUCK, IG_MAX_TICKS },
        { "jitter", IG_FAULT_CLOCK_JITTER, 20000.0, 50000, IG_ALARM_DEADLINE_MISSED, IG_MAX_TICKS },
        { "occl_down", IG_FAULT_OCCLUSION_DOWNSTREAM, 500.0, 100000, IG_ALARM_OCCLUSION_DOWNSTREAM, IG_MAX_TICKS },
        { "occl_up", IG_FAULT_OCCLUSION_UPSTREAM, -150.0, 100000, IG_ALARM_OCCLUSION_UPSTREAM, IG_MAX_TICKS },
        { "free_flow", IG_FAULT_FREE_FLOW, 60.0, 100000, IG_ALARM_FREE_FLOW, IG_MAX_TICKS },
    };
    size_t i;

    printf("check period %u us, deadline %u us, fault start %u us\n",
           (unsigned)IG_CHECK_PERIOD_US, (unsigned)IG_DEADLINE_US,
           (unsigned)IG_FAULT_START_US);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        run_case(&cases[i]);
    }
    return ig_test_finish("test_integration");
}
