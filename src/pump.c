/* Sangeeta Sinha | VigilAI Solutions LLC */
#include "pump.h"

#define IG_NOISE_SEED 0x12345678u

/* One LCG step. The high bits are used, so successive values spread well. */
static double ig_noise_next(uint32_t *state)
{
    uint32_t v;

    *state = *state * 1103515245u + 12345u;
    v = (*state >> 16) & 0x7FFFu;
    return ((double)v / 32768.0 - 0.5) * 0.01;
}

/* Recompute the sensor reading from the actual rate plus fresh noise.
   A stuck sensor holds its frozen value instead. */
static void ig_sensor_update(ig_pump_t *p)
{
    double noise;

    if (p->sensor_stuck) {
        p->sensor_rate_ml_per_h = p->stuck_value;
        return;
    }
    if (!p->sensor_ok)
        return;
    noise = ig_noise_next(&p->noise_state);
    p->sensor_rate_ml_per_h = ig_pump_effective_flow(p) * (1.0 + noise);
}

void ig_pump_init(ig_pump_t *p, double set_rate_ml_per_h, double max_rate_ml_per_h, double max_dose_mg, double max_volume_ml, double concentration_mg_per_ml)
{
    p->set_rate_ml_per_h = set_rate_ml_per_h;
    p->max_rate_ml_per_h = max_rate_ml_per_h;
    p->max_dose_mg = max_dose_mg;
    p->max_volume_ml = max_volume_ml;
    p->concentration_mg_per_ml = concentration_mg_per_ml;
    p->delivered_volume_ml = 0.0;
    p->delivered_dose_mg = 0.0;
    p->actual_rate_ml_per_h = set_rate_ml_per_h;
    p->sensor_rate_ml_per_h = set_rate_ml_per_h;
    p->running = 0;
    p->sensor_ok = 1;
    p->sensor_stuck = 0;
    p->stuck_value = 0.0;
    p->tick = 0;
    p->now_us = 0;
    p->noise_state = IG_NOISE_SEED;
    p->downstream_pressure_mmhg = IG_PUMP_NOMINAL_DOWNSTREAM_MMHG;
    p->upstream_pressure_mmhg = IG_PUMP_NOMINAL_UPSTREAM_MMHG;
    p->free_flow_ml_per_h = 0.0;
    p->clamp_closed = 0;
}

double ig_pump_effective_flow(const ig_pump_t *p)
{
    double flow = 0.0;

    if (p->running)
        flow += p->actual_rate_ml_per_h;
    if (!p->clamp_closed)
        flow += p->free_flow_ml_per_h;
    return flow;
}

void ig_pump_start(ig_pump_t *p)
{
    p->running = 1;
    p->clamp_closed = 0;
    p->actual_rate_ml_per_h = p->set_rate_ml_per_h;
}

void ig_pump_halt(ig_pump_t *p)
{
    p->running = 0;
    p->clamp_closed = 1;
    p->actual_rate_ml_per_h = 0.0;
}

void ig_pump_tick(ig_pump_t *p, ig_time_us dt_us)
{
    p->now_us += dt_us;
    p->tick++;
    if (ig_pump_effective_flow(p) > 0.0) {
        p->delivered_volume_ml += ig_pump_effective_flow(p) * ((double)dt_us / 3.6e9);
        p->delivered_dose_mg = p->delivered_volume_ml * p->concentration_mg_per_ml;
    }
    ig_sensor_update(p);
}

int ig_pump_read_sensor(const ig_pump_t *p, double *out_rate_ml_per_h)
{
    if (!p->sensor_ok || out_rate_ml_per_h == NULL)
        return 0;
    *out_rate_ml_per_h = p->sensor_rate_ml_per_h;
    return 1;
}

double ig_pump_delivered_volume_ml(const ig_pump_t *p)
{
    return p->delivered_volume_ml;
}

double ig_pump_delivered_dose_mg(const ig_pump_t *p)
{
    return p->delivered_dose_mg;
}

void ig_pump_set_actual_rate(ig_pump_t *p, double rate_ml_per_h)
{
    p->actual_rate_ml_per_h = rate_ml_per_h;
}

void ig_pump_set_sensor_ok(ig_pump_t *p, int ok)
{
    p->sensor_ok = ok;
}

void ig_pump_set_sensor_stuck(ig_pump_t *p, int stuck)
{
    if (stuck) {
        p->stuck_value = p->sensor_rate_ml_per_h;
        p->sensor_stuck = 1;
    } else {
        p->sensor_stuck = 0;
    }
}

void ig_pump_set_downstream_pressure(ig_pump_t *p, double mmhg)
{
    p->downstream_pressure_mmhg = mmhg;
}

void ig_pump_set_upstream_pressure(ig_pump_t *p, double mmhg)
{
    p->upstream_pressure_mmhg = mmhg;
}

void ig_pump_set_free_flow(ig_pump_t *p, double rate_ml_per_h)
{
    p->free_flow_ml_per_h = rate_ml_per_h;
}
