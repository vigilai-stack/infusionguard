/* Sangeeta Sinha | VigilAI Solutions LLC */
#include "test.h"
#include "monitor.h"
#include "audit.h"

#include <string.h>

/* Check period 1 ms, deadline 5 ms. Pump: set rate 10 mL/h, max rate
   20 mL/h, max dose 100 mg, max volume 100 mL, concentration 1 mg/mL. */
static void make_pump(ig_pump_t *p)
{
    ig_pump_init(p, 10.0, 20.0, 100.0, 100.0, 1.0);
    ig_pump_start(p);
}

static void make_monitor(ig_monitor_t *m)
{
    ig_monitor_init(m, IG_TICK_US, 5 * IG_TICK_US);
}

/* One tick, then one check at the pump clock. */
static ig_alarm_t tick_check(ig_monitor_t *m, ig_pump_t *p, ig_audit_t *audit)
{
    ig_pump_tick(p, IG_TICK_US);
    return ig_monitor_check(m, p, p->now_us, audit);
}

static void test_rate_high(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_actual_rate(&p, 31.2);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_RATE_HIGH);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.alarms_raised == 1);
    IG_CHECK(m.halts == 1);
    IG_CHECK(m.last_alarm == IG_ALARM_RATE_HIGH);
    IG_CHECK(m.last_alarm_us == p.now_us);
    IG_CHECK(m.last_latency_ns > 0);
    printf("rate_high latency: %llu ns (%.3f us)\n",
           (unsigned long long)m.last_latency_ns, m.last_latency_us);
}

static void test_dose_high(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    /* Tiny max dose: one tick at 10 mL/h delivers about 0.0000028 mg. */
    ig_pump_init(&p, 10.0, 20.0, 0.000001, 100.0, 1.0);
    ig_pump_start(&p);
    make_monitor(&m);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_DOSE_HIGH);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.last_alarm == IG_ALARM_DOSE_HIGH);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_volume_high(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    /* Tiny max volume, huge max dose so dose does not fire first. */
    ig_pump_init(&p, 10.0, 20.0, 1.0e9, 0.000001, 1.0);
    ig_pump_start(&p);
    make_monitor(&m);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_VOLUME_HIGH);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.last_alarm == IG_ALARM_VOLUME_HIGH);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_sensor_dropout(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_sensor_ok(&p, 0);

    /* One missed reading alone is not an alarm. */
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_NONE);
    IG_CHECK(p.running == 1);

    /* The second consecutive miss is. */
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_SENSOR_DROPOUT);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.last_alarm == IG_ALARM_SENSOR_DROPOUT);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_sensor_stuck(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a = IG_ALARM_NONE;
    int i;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_sensor_stuck(&p, 1);

    /* The first four identical readings pass; the fifth trips the alarm. */
    for (i = 0; i < 4; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        IG_CHECK(p.running == 1);
    }
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_SENSOR_STUCK);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.last_alarm == IG_ALARM_SENSOR_STUCK);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_deadline_missed(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    make_pump(&p);
    make_monitor(&m);

    /* The first check never counts as missed, even far into the run. */
    ig_pump_tick(&p, 1000000);
    a = ig_monitor_check(&m, &p, p.now_us, NULL);
    IG_CHECK(a == IG_ALARM_NONE);
    IG_CHECK(m.checks_run == 1);

    /* Jump the clock past the 5 ms deadline. */
    ig_pump_tick(&p, 6000);
    a = ig_monitor_check(&m, &p, p.now_us, NULL);
    IG_CHECK(a == IG_ALARM_DEADLINE_MISSED);
    IG_CHECK(m.missed_deadlines == 1);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.last_alarm == IG_ALARM_DEADLINE_MISSED);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_halt_stops_pump(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    double vol_before;
    double dose_before;
    int i;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_actual_rate(&p, 31.2);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_RATE_HIGH);

    /* After the halt, ticks deliver nothing more. */
    vol_before = ig_pump_delivered_volume_ml(&p);
    dose_before = ig_pump_delivered_dose_mg(&p);
    for (i = 0; i < 10; i++) {
        ig_pump_tick(&p, IG_TICK_US);
    }
    IG_CHECK(ig_pump_delivered_volume_ml(&p) == vol_before);
    IG_CHECK(ig_pump_delivered_dose_mg(&p) == dose_before);
}

static void test_healthy_run(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a = IG_ALARM_NONE;
    int i;

    make_pump(&p);
    make_monitor(&m);
    for (i = 0; i < 200; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(m.checks_run == 200);
    IG_CHECK(m.alarms_raised == 0);
    IG_CHECK(m.halts == 0);
    IG_CHECK(p.running == 1);
}

static void test_audit_on_breach(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_audit_t audit;
    ig_alarm_t a;
    int rc;
    const char *path = "/tmp/ig_test_audit.log";

    make_pump(&p);
    make_monitor(&m);
    rc = ig_audit_open(&audit, path);
    IG_CHECK(rc == 0);
    IG_CHECK(audit.count == 1); /* genesis entry only */

    ig_pump_set_actual_rate(&p, 31.2);
    a = tick_check(&m, &p, &audit);
    IG_CHECK(a == IG_ALARM_RATE_HIGH);
    IG_CHECK(audit.count == 2); /* genesis + one ALARM entry */
    ig_audit_close(&audit);

    rc = ig_audit_verify(path);
    IG_CHECK(rc == 0);
}

static void test_null_audit(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    /* No audit log: still halt, still return the alarm. */
    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_actual_rate(&p, 31.2);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_RATE_HIGH);
    IG_CHECK(p.running == 0);
}

static void test_alarm_names(void)
{
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_NONE), "NONE") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_RATE_HIGH), "RATE_HIGH") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_DOSE_HIGH), "DOSE_HIGH") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_VOLUME_HIGH), "VOLUME_HIGH") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_SENSOR_DROPOUT), "SENSOR_DROPOUT") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_SENSOR_STUCK), "SENSOR_STUCK") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_DEADLINE_MISSED), "DEADLINE_MISSED") == 0);
}

int main(void)
{
    test_rate_high();
    test_dose_high();
    test_volume_high();
    test_sensor_dropout();
    test_sensor_stuck();
    test_deadline_missed();
    test_halt_stops_pump();
    test_healthy_run();
    test_audit_on_breach();
    test_null_audit();
    test_alarm_names();
    return ig_test_finish("test_monitor");
}
