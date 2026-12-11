/* Sangeeta Sinha | VigilAI Solutions LLC */
/* Occlusion and free-flow safety faults: detection, latching, halt,
   clamp, audit entry, and operator acknowledgement. */
#include <string.h>

#include "test.h"
#include "pump.h"
#include "monitor.h"
#include "faults.h"
#include "audit.h"

/* Same pump as test_monitor: set 10 mL/h, max 20 mL/h. */
static void make_pump(ig_pump_t *p)
{
    ig_pump_init(p, 10.0, 20.0, 100.0, 100.0, 1.0);
    ig_pump_start(p);
}

static void make_monitor(ig_monitor_t *m)
{
    ig_monitor_init(m, IG_TICK_US, 5 * IG_TICK_US);
}

static ig_alarm_t tick_check(ig_monitor_t *m, ig_pump_t *p, ig_audit_t *audit)
{
    ig_pump_tick(p, IG_TICK_US);
    return ig_monitor_check(m, p, p->now_us, audit);
}

static void test_defaults(void)
{
    ig_pump_t p;
    ig_monitor_t m;

    make_pump(&p);
    make_monitor(&m);
    IG_CHECK(p.downstream_pressure_mmhg == IG_PUMP_NOMINAL_DOWNSTREAM_MMHG);
    IG_CHECK(p.upstream_pressure_mmhg == IG_PUMP_NOMINAL_UPSTREAM_MMHG);
    IG_CHECK(p.free_flow_ml_per_h == 0.0);
    IG_CHECK(p.clamp_closed == 0);
    IG_CHECK(m.occl_samples == IG_OCCL_SAMPLES);
    IG_CHECK(m.free_flow_samples == IG_FREE_FLOW_SAMPLES);
    IG_CHECK(m.latched == 0);
    IG_CHECK(m.latched_alarm == IG_ALARM_NONE);
}

static void test_downstream_occlusion(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_downstream_pressure(&p, 450.0);

    /* N-1 samples over threshold are not an alarm yet. */
    for (i = 0; i < IG_OCCL_SAMPLES - 1; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        IG_CHECK(p.running == 1);
    }
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_OCCLUSION_DOWNSTREAM);
    IG_CHECK(p.running == 0);
    IG_CHECK(p.clamp_closed == 1);
    IG_CHECK(m.latched == 1);
    IG_CHECK(m.latched_alarm == IG_ALARM_OCCLUSION_DOWNSTREAM);
    IG_CHECK(m.last_alarm == IG_ALARM_OCCLUSION_DOWNSTREAM);
    IG_CHECK(m.alarms_raised == 1);
    IG_CHECK(m.last_latency_ns > 0);
}

static void test_downstream_spike_not_persistent(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    /* A short pressure blip (one sample less than N), then normal: no
       alarm, and the counter resets. */
    make_pump(&p);
    make_monitor(&m);
    for (i = 0; i < 3; i++) {
        ig_pump_set_downstream_pressure(&p, 450.0);
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        ig_pump_set_downstream_pressure(&p, IG_PUMP_NOMINAL_DOWNSTREAM_MMHG);
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        IG_CHECK(m.occl_down_count == 0);
    }
    IG_CHECK(p.running == 1);
    IG_CHECK(m.alarms_raised == 0);

    /* Exactly at the threshold is not over it. */
    ig_pump_set_downstream_pressure(&p, IG_OCCL_DOWNSTREAM_HIGH_MMHG);
    for (i = 0; i < 10; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(p.running == 1);
}

static void test_upstream_occlusion(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_upstream_pressure(&p, -180.0);
    for (i = 0; i < IG_OCCL_SAMPLES - 1; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_OCCLUSION_UPSTREAM);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.latched == 1);
    IG_CHECK(m.latched_alarm == IG_ALARM_OCCLUSION_UPSTREAM);
}

static void test_occlusion_latches(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_audit_t audit;
    ig_alarm_t a;
    int i;
    const char *path = "/tmp/ig_test_safety_latch.log";

    make_pump(&p);
    make_monitor(&m);
    IG_CHECK(ig_audit_open(&audit, path) == 0);
    ig_pump_set_downstream_pressure(&p, 450.0);
    for (i = 0; i < IG_OCCL_SAMPLES; i++) {
        a = tick_check(&m, &p, &audit);
    }
    IG_CHECK(a == IG_ALARM_OCCLUSION_DOWNSTREAM);
    IG_CHECK(audit.count == 2); /* genesis + one ALARM */

    /* The line clears, but the alarm stays latched. */
    ig_pump_set_downstream_pressure(&p, IG_PUMP_NOMINAL_DOWNSTREAM_MMHG);
    for (i = 0; i < 5; i++) {
        a = tick_check(&m, &p, &audit);
        IG_CHECK(a == IG_ALARM_OCCLUSION_DOWNSTREAM);
        IG_CHECK(p.running == 0);
    }

    /* Someone restarts the pump without acknowledging: the next check
       halts it again. */
    ig_pump_start(&p);
    a = tick_check(&m, &p, &audit);
    IG_CHECK(a == IG_ALARM_OCCLUSION_DOWNSTREAM);
    IG_CHECK(p.running == 0);
    IG_CHECK(p.clamp_closed == 1);

    /* Still one alarm entry: the latch does not flood the audit log. */
    IG_CHECK(audit.count == 2);
    IG_CHECK(m.alarms_raised == 1);

    /* Operator acknowledges, pump restarts, healthy checks pass. */
    ig_monitor_clear_latch(&m);
    IG_CHECK(m.latched == 0);
    IG_CHECK(m.latched_alarm == IG_ALARM_NONE);
    IG_CHECK(m.occl_down_count == 0);
    ig_pump_start(&p);
    for (i = 0; i < 20; i++) {
        a = tick_check(&m, &p, &audit);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(p.running == 1);
    ig_audit_close(&audit);
    IG_CHECK(ig_audit_verify(path) == 0);
}

static void test_free_flow_while_stopped(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    /* Pump never started, clamp open (set loaded but door clamp not
       engaged): gravity flow reaches the patient. */
    ig_pump_init(&p, 10.0, 20.0, 100.0, 100.0, 1.0);
    make_monitor(&m);
    ig_pump_set_free_flow(&p, 8.0);
    for (i = 0; i < IG_FREE_FLOW_SAMPLES - 1; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(ig_pump_delivered_volume_ml(&p) > 0.0);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_FREE_FLOW);
    IG_CHECK(m.latched == 1);
    IG_CHECK(p.clamp_closed == 1);
    IG_CHECK(p.running == 0);
}

static void test_free_flow_stopped_after_halt(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    double vol;
    int i;

    /* After the free-flow halt the clamp is closed: nothing more is
       delivered even though the gravity source is still there. */
    ig_pump_init(&p, 10.0, 20.0, 100.0, 100.0, 1.0);
    make_monitor(&m);
    ig_pump_set_free_flow(&p, 8.0);
    for (i = 0; i < IG_FREE_FLOW_SAMPLES; i++) {
        a = tick_check(&m, &p, NULL);
    }
    IG_CHECK(a == IG_ALARM_FREE_FLOW);
    vol = ig_pump_delivered_volume_ml(&p);
    for (i = 0; i < 50; i++) {
        ig_pump_tick(&p, IG_TICK_US);
    }
    IG_CHECK(ig_pump_delivered_volume_ml(&p) == vol);
    IG_CHECK(ig_pump_effective_flow(&p) == 0.0);
}

static void test_free_flow_over_command(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    /* Running at 10 mL/h with 4 mL/h extra gravity flow: measured about
       14 mL/h, over 10 * 1.25 = 12.5, under the 20 mL/h max rate. */
    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_free_flow(&p, 4.0);
    for (i = 0; i < IG_FREE_FLOW_SAMPLES - 1; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
        IG_CHECK(p.running == 1);
    }
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_FREE_FLOW);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.latched_alarm == IG_ALARM_FREE_FLOW);
}

static void test_free_flow_within_margin(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a = IG_ALARM_NONE;
    int i;

    /* 1 mL/h extra on 10 mL/h is inside the 25% margin: no alarm. */
    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_free_flow(&p, 1.0);
    for (i = 0; i < 200; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(p.running == 1);
    IG_CHECK(m.free_flow_count == 0);
}

static void test_rate_high_wins_over_free_flow(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;

    /* A big free flow that also crosses the max rate is caught as
       RATE_HIGH on the first check, without waiting for N samples. */
    make_pump(&p);
    make_monitor(&m);
    ig_pump_set_free_flow(&p, 30.0);
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_RATE_HIGH);
    IG_CHECK(p.running == 0);
    IG_CHECK(m.latched == 0);
}

static void test_stopped_pump_no_false_free_flow(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    /* Halted pump with no gravity flow reads zero: no alarm. */
    make_pump(&p);
    make_monitor(&m);
    ig_pump_halt(&p);
    for (i = 0; i < 50; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    IG_CHECK(m.free_flow_count == 0);
}

static void test_custom_thresholds(void)
{
    ig_pump_t p;
    ig_monitor_t m;
    ig_alarm_t a;
    int i;

    /* Thresholds and sample counts are settable per monitor. */
    make_pump(&p);
    make_monitor(&m);
    m.occl_downstream_high_mmhg = 100.0;
    m.occl_samples = 5;
    ig_pump_set_downstream_pressure(&p, 150.0);
    for (i = 0; i < 4; i++) {
        a = tick_check(&m, &p, NULL);
        IG_CHECK(a == IG_ALARM_NONE);
    }
    a = tick_check(&m, &p, NULL);
    IG_CHECK(a == IG_ALARM_OCCLUSION_DOWNSTREAM);
}

static void test_fault_injector_occlusion(void)
{
    ig_pump_t p;
    ig_fault_t f;

    make_pump(&p);
    ig_fault_arm(&f, IG_FAULT_OCCLUSION_DOWNSTREAM, 0, 10000, 500.0);
    ig_fault_apply(&f, &p, 0);
    IG_CHECK(p.downstream_pressure_mmhg == 500.0);
    IG_CHECK(p.actual_rate_ml_per_h == 0.0);
    ig_fault_clear(&f, &p);
    IG_CHECK(p.downstream_pressure_mmhg == IG_PUMP_NOMINAL_DOWNSTREAM_MMHG);
    IG_CHECK(p.actual_rate_ml_per_h == 10.0);

    make_pump(&p);
    ig_fault_arm(&f, IG_FAULT_OCCLUSION_UPSTREAM, 0, 10000, -150.0);
    ig_fault_apply(&f, &p, 0);
    IG_CHECK(p.upstream_pressure_mmhg == -150.0);
    IG_CHECK(p.actual_rate_ml_per_h == 0.0);
    /* Window ends: restored. */
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(p.upstream_pressure_mmhg == IG_PUMP_NOMINAL_UPSTREAM_MMHG);
    IG_CHECK(p.actual_rate_ml_per_h == 10.0);
}

static void test_fault_injector_free_flow(void)
{
    ig_pump_t p;
    ig_fault_t f;

    make_pump(&p);
    ig_fault_arm(&f, IG_FAULT_FREE_FLOW, 0, 10000, 6.0);
    ig_fault_apply(&f, &p, 0);
    IG_CHECK(p.free_flow_ml_per_h == 6.0);
    IG_CHECK(ig_pump_effective_flow(&p) == 16.0);
    ig_fault_clear(&f, &p);
    IG_CHECK(p.free_flow_ml_per_h == 0.0);
    IG_CHECK(ig_pump_effective_flow(&p) == 10.0);
}

static void test_names(void)
{
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_OCCLUSION_DOWNSTREAM), "OCCLUSION_DOWNSTREAM") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_OCCLUSION_UPSTREAM), "OCCLUSION_UPSTREAM") == 0);
    IG_CHECK(strcmp(ig_alarm_name(IG_ALARM_FREE_FLOW), "FREE_FLOW") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_OCCLUSION_DOWNSTREAM), "OCCLUSION_DOWNSTREAM") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_OCCLUSION_UPSTREAM), "OCCLUSION_UPSTREAM") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_FREE_FLOW), "FREE_FLOW") == 0);
    IG_CHECK(ig_alarm_latches(IG_ALARM_OCCLUSION_DOWNSTREAM) == 1);
    IG_CHECK(ig_alarm_latches(IG_ALARM_OCCLUSION_UPSTREAM) == 1);
    IG_CHECK(ig_alarm_latches(IG_ALARM_FREE_FLOW) == 1);
    IG_CHECK(ig_alarm_latches(IG_ALARM_RATE_HIGH) == 0);
    IG_CHECK(ig_alarm_latches(IG_ALARM_NONE) == 0);
}

int main(void)
{
    test_defaults();
    test_downstream_occlusion();
    test_downstream_spike_not_persistent();
    test_upstream_occlusion();
    test_occlusion_latches();
    test_free_flow_while_stopped();
    test_free_flow_stopped_after_halt();
    test_free_flow_over_command();
    test_free_flow_within_margin();
    test_rate_high_wins_over_free_flow();
    test_stopped_pump_no_false_free_flow();
    test_custom_thresholds();
    test_fault_injector_occlusion();
    test_fault_injector_free_flow();
    test_names();
    return ig_test_finish("test_safety");
}
