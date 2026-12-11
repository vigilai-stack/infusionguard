/* Sangeeta Sinha | VigilAI Solutions LLC */
#include "faults.h"

void ig_fault_arm(ig_fault_t *f, ig_fault_kind_t kind, ig_time_us start_us, ig_time_us duration_us, double magnitude)
{
    if (f == NULL) {
        return;
    }
    f->kind = kind;
    f->start_us = start_us;
    f->duration_us = duration_us;
    f->magnitude = magnitude;
    f->active = 0;
    f->saved_rate = 0.0;
    f->frozen_value = 0.0;
    f->saved_pressure = 0.0;
}

int ig_fault_active(const ig_fault_t *f, ig_time_us now_us)
{
    if (f == NULL || f->kind == IG_FAULT_NONE) {
        return 0;
    }
    return now_us >= f->start_us && now_us < f->start_us + f->duration_us;
}

/* Restore the pump to its pre-fault state. Only called when the fault was
   active, so it never touches a pump that was never faulted. */
static void ig_fault_restore(ig_fault_t *f, ig_pump_t *p)
{
    switch (f->kind) {
    case IG_FAULT_SENSOR_DROPOUT:
        ig_pump_set_sensor_ok(p, 1);
        break;
    case IG_FAULT_RATE_SPIKE:
        ig_pump_set_actual_rate(p, f->saved_rate);
        break;
    case IG_FAULT_STUCK_SENSOR:
        ig_pump_set_sensor_stuck(p, 0);
        break;
    case IG_FAULT_OCCLUSION_DOWNSTREAM:
        ig_pump_set_downstream_pressure(p, f->saved_pressure);
        if (p->running) {
            ig_pump_set_actual_rate(p, f->saved_rate);
        }
        break;
    case IG_FAULT_OCCLUSION_UPSTREAM:
        ig_pump_set_upstream_pressure(p, f->saved_pressure);
        if (p->running) {
            ig_pump_set_actual_rate(p, f->saved_rate);
        }
        break;
    case IG_FAULT_FREE_FLOW:
        ig_pump_set_free_flow(p, 0.0);
        break;
    case IG_FAULT_CLOCK_JITTER:
    case IG_FAULT_NONE:
    default:
        break;
    }
}

void ig_fault_apply(ig_fault_t *f, ig_pump_t *p, ig_time_us now_us)
{
    double reading;

    if (f == NULL || p == NULL) {
        return;
    }

    if (!ig_fault_active(f, now_us)) {
        if (f->active) {
            ig_fault_restore(f, p);
            f->active = 0;
        }
        return;
    }

    if (!f->active) {
        /* First tick inside the window: save the pre-fault state. */
        if (f->kind == IG_FAULT_RATE_SPIKE) {
            f->saved_rate = p->actual_rate_ml_per_h;
        }
        if (f->kind == IG_FAULT_STUCK_SENSOR) {
            if (ig_pump_read_sensor(p, &reading)) {
                f->frozen_value = reading;
            } else {
                f->frozen_value = p->sensor_rate_ml_per_h;
            }
            p->stuck_value = f->frozen_value;
        }
        if (f->kind == IG_FAULT_OCCLUSION_DOWNSTREAM) {
            f->saved_rate = p->actual_rate_ml_per_h;
            f->saved_pressure = p->downstream_pressure_mmhg;
        }
        if (f->kind == IG_FAULT_OCCLUSION_UPSTREAM) {
            f->saved_rate = p->actual_rate_ml_per_h;
            f->saved_pressure = p->upstream_pressure_mmhg;
        }
        f->active = 1;
    }

    switch (f->kind) {
    case IG_FAULT_SENSOR_DROPOUT:
        ig_pump_set_sensor_ok(p, 0);
        break;
    case IG_FAULT_RATE_SPIKE:
        ig_pump_set_actual_rate(p, f->magnitude);
        break;
    case IG_FAULT_STUCK_SENSOR:
        p->stuck_value = f->frozen_value;
        ig_pump_set_sensor_stuck(p, 1);
        break;
    case IG_FAULT_OCCLUSION_DOWNSTREAM:
        /* Blocked patient line: nothing gets through, pressure builds. */
        ig_pump_set_downstream_pressure(p, f->magnitude);
        ig_pump_set_actual_rate(p, 0.0);
        break;
    case IG_FAULT_OCCLUSION_UPSTREAM:
        /* Blocked bag line: the pump pulls a vacuum and delivers nothing. */
        ig_pump_set_upstream_pressure(p, f->magnitude);
        ig_pump_set_actual_rate(p, 0.0);
        break;
    case IG_FAULT_FREE_FLOW:
        ig_pump_set_free_flow(p, f->magnitude);
        break;
    case IG_FAULT_CLOCK_JITTER:
    case IG_FAULT_NONE:
    default:
        break;
    }
}

void ig_fault_clear(ig_fault_t *f, ig_pump_t *p)
{
    if (f == NULL || p == NULL) {
        return;
    }
    if (f->active) {
        ig_fault_restore(f, p);
        f->active = 0;
    }
}

ig_time_us ig_fault_jitter_delay_us(const ig_fault_t *f)
{
    if (f == NULL || !f->active || f->kind != IG_FAULT_CLOCK_JITTER) {
        return 0;
    }
    return (ig_time_us)f->magnitude;
}

const char *ig_fault_name(ig_fault_kind_t kind)
{
    switch (kind) {
    case IG_FAULT_NONE:
        return "NONE";
    case IG_FAULT_SENSOR_DROPOUT:
        return "SENSOR_DROPOUT";
    case IG_FAULT_RATE_SPIKE:
        return "RATE_SPIKE";
    case IG_FAULT_STUCK_SENSOR:
        return "STUCK_SENSOR";
    case IG_FAULT_CLOCK_JITTER:
        return "CLOCK_JITTER";
    case IG_FAULT_OCCLUSION_DOWNSTREAM:
        return "OCCLUSION_DOWNSTREAM";
    case IG_FAULT_OCCLUSION_UPSTREAM:
        return "OCCLUSION_UPSTREAM";
    case IG_FAULT_FREE_FLOW:
        return "FREE_FLOW";
    default:
        return "NONE";
    }
}
