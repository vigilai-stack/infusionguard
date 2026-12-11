/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>

#include "monitor.h"
#include "qnx_platform.h"

void ig_monitor_init(ig_monitor_t *m, ig_time_us check_period_us, ig_time_us deadline_us)
{
    m->check_period_us = check_period_us;
    m->deadline_us = deadline_us;
    m->last_check_us = 0;
    m->checks_run = 0;
    m->missed_deadlines = 0;
    m->alarms_raised = 0;
    m->halts = 0;
    m->last_alarm = IG_ALARM_NONE;
    m->last_alarm_us = 0;
    m->last_latency_us = 0.0;
    m->last_latency_ns = 0;
    m->last_sensor_value = 0.0;
    m->sensor_seen_count = 0;
    m->sensor_same_count = 0;
    m->sensor_miss_count = 0;
    m->occl_downstream_high_mmhg = IG_OCCL_DOWNSTREAM_HIGH_MMHG;
    m->occl_upstream_low_mmhg = IG_OCCL_UPSTREAM_LOW_MMHG;
    m->occl_samples = IG_OCCL_SAMPLES;
    m->occl_down_count = 0;
    m->occl_up_count = 0;
    m->free_flow_margin = IG_FREE_FLOW_MARGIN;
    m->free_flow_stopped_ml_h = IG_FREE_FLOW_STOPPED_ML_H;
    m->free_flow_samples = IG_FREE_FLOW_SAMPLES;
    m->free_flow_count = 0;
    m->latched = 0;
    m->latched_alarm = IG_ALARM_NONE;
}

void ig_monitor_clear_latch(ig_monitor_t *m)
{
    m->latched = 0;
    m->latched_alarm = IG_ALARM_NONE;
    m->occl_down_count = 0;
    m->occl_up_count = 0;
    m->free_flow_count = 0;
}

int ig_alarm_latches(ig_alarm_t alarm)
{
    return alarm == IG_ALARM_OCCLUSION_DOWNSTREAM ||
           alarm == IG_ALARM_OCCLUSION_UPSTREAM ||
           alarm == IG_ALARM_FREE_FLOW;
}

ig_alarm_t ig_monitor_check(ig_monitor_t *m, ig_pump_t *p, ig_time_us now_us, ig_audit_t *audit)
{
    uint64_t start_ns = ig_monotonic_ns();
    ig_alarm_t alarm = IG_ALARM_NONE;
    char detail[IG_AUDIT_DETAIL_LEN];
    double rate = 0.0;
    int have_reading = 0;

    /* 0. Latched safety fault: keep the pump halted and keep reporting the
       alarm. No new audit entry; the alarm was logged when it latched. */
    if (m->latched) {
        if (p->running) {
            ig_pump_halt(p);
            m->halts++;
        }
        m->last_check_us = now_us;
        m->checks_run++;
        return m->latched_alarm;
    }

    /* 1. Deadline: the check itself was late. Never fires on the first check. */
    if (m->checks_run > 0 && (now_us - m->last_check_us) > m->deadline_us) {
        m->missed_deadlines++;
        snprintf(detail, sizeof detail, "deadline_missed_gap_%llu_us",
                 (unsigned long long)(now_us - m->last_check_us));
        alarm = IG_ALARM_DEADLINE_MISSED;
        goto breach;
    }

    /* 1b. Occlusion, from the line pressure sensors. */
    if (p->downstream_pressure_mmhg > m->occl_downstream_high_mmhg) {
        m->occl_down_count++;
    } else {
        m->occl_down_count = 0;
    }
    if (p->upstream_pressure_mmhg < m->occl_upstream_low_mmhg) {
        m->occl_up_count++;
    } else {
        m->occl_up_count = 0;
    }
    if (m->occl_down_count >= m->occl_samples) {
        snprintf(detail, sizeof detail, "occlusion_downstream_%.1f_mmhg",
                 p->downstream_pressure_mmhg);
        alarm = IG_ALARM_OCCLUSION_DOWNSTREAM;
        goto breach;
    }
    if (m->occl_up_count >= m->occl_samples) {
        snprintf(detail, sizeof detail, "occlusion_upstream_%.1f_mmhg",
                 p->upstream_pressure_mmhg);
        alarm = IG_ALARM_OCCLUSION_UPSTREAM;
        goto breach;
    }

    /* 2. Sensor dropout: two consecutive checks with no sensor reading. */
    have_reading = ig_pump_read_sensor(p, &rate);
    if (!have_reading) {
        m->sensor_miss_count++;
        m->sensor_same_count = 0;
        if (m->sensor_miss_count >= 2) {
            snprintf(detail, sizeof detail, "sensor_dropout_2_missed");
            alarm = IG_ALARM_SENSOR_DROPOUT;
            goto breach;
        }
    } else {
        m->sensor_miss_count = 0;
        m->sensor_seen_count++;

        /* 3. Stuck sensor: five consecutive identical readings while running. */
        if (rate == m->last_sensor_value) {
            m->sensor_same_count++;
        } else {
            m->sensor_same_count = 1;
            m->last_sensor_value = rate;
        }
        if (p->running && m->sensor_same_count >= 5) {
            snprintf(detail, sizeof detail, "sensor_stuck_%.2f_ml_h", rate);
            alarm = IG_ALARM_SENSOR_STUCK;
            goto breach;
        }

        /* 4. Rate above the pump maximum. */
        if (rate > p->max_rate_ml_per_h) {
            snprintf(detail, sizeof detail, "rate_high_%.2f_ml_h", rate);
            alarm = IG_ALARM_RATE_HIGH;
            goto breach;
        }

        /* 4b. Free flow: flow while stopped, or flow well above command. */
        if ((!p->running && rate > m->free_flow_stopped_ml_h) ||
            (p->running && rate > p->set_rate_ml_per_h * (1.0 + m->free_flow_margin))) {
            m->free_flow_count++;
        } else {
            m->free_flow_count = 0;
        }
        if (m->free_flow_count >= m->free_flow_samples) {
            snprintf(detail, sizeof detail, "free_flow_%.2f_ml_h_%s", rate,
                     p->running ? "running" : "stopped");
            alarm = IG_ALARM_FREE_FLOW;
            goto breach;
        }
    }

    /* 5. Dose above the maximum dose. */
    if (ig_pump_delivered_dose_mg(p) > p->max_dose_mg) {
        snprintf(detail, sizeof detail, "dose_high_%.2f_mg", ig_pump_delivered_dose_mg(p));
        alarm = IG_ALARM_DOSE_HIGH;
        goto breach;
    }

    /* 6. Volume above the maximum volume. */
    if (ig_pump_delivered_volume_ml(p) > p->max_volume_ml) {
        snprintf(detail, sizeof detail, "volume_high_%.2f_ml", ig_pump_delivered_volume_ml(p));
        alarm = IG_ALARM_VOLUME_HIGH;
        goto breach;
    }

    m->last_check_us = now_us;
    m->checks_run++;
    return IG_ALARM_NONE;

breach:
    ig_pump_halt(p);
    m->last_latency_ns = ig_monotonic_ns() - start_ns;
    m->last_latency_us = (double)m->last_latency_ns / 1000.0;
    if (audit != NULL) {
        ig_audit_append(audit, now_us, "ALARM", detail);
    }
    m->alarms_raised++;
    m->halts++;
    m->last_alarm = alarm;
    m->last_alarm_us = now_us;
    if (ig_alarm_latches(alarm)) {
        m->latched = 1;
        m->latched_alarm = alarm;
    }
    return alarm;
}

const char *ig_alarm_name(ig_alarm_t alarm)
{
    switch (alarm) {
    case IG_ALARM_NONE:
        return "NONE";
    case IG_ALARM_RATE_HIGH:
        return "RATE_HIGH";
    case IG_ALARM_DOSE_HIGH:
        return "DOSE_HIGH";
    case IG_ALARM_VOLUME_HIGH:
        return "VOLUME_HIGH";
    case IG_ALARM_SENSOR_DROPOUT:
        return "SENSOR_DROPOUT";
    case IG_ALARM_SENSOR_STUCK:
        return "SENSOR_STUCK";
    case IG_ALARM_DEADLINE_MISSED:
        return "DEADLINE_MISSED";
    case IG_ALARM_OCCLUSION_DOWNSTREAM:
        return "OCCLUSION_DOWNSTREAM";
    case IG_ALARM_OCCLUSION_UPSTREAM:
        return "OCCLUSION_UPSTREAM";
    case IG_ALARM_FREE_FLOW:
        return "FREE_FLOW";
    default:
        return "NONE";
    }
}
