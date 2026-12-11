/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_PUMP_H
#define IG_PUMP_H

#include "common.h"

/* Simulated infusion pump. Rates in mL per hour, volumes in mL, doses in mg.
   The sensor reading carries small deterministic noise (seeded, fixed seed),
   so a healthy reading changes slightly every tick. A stuck sensor repeats
   one value exactly, which is how the monitor tells the two apart. */
typedef struct {
    double set_rate_ml_per_h;
    double max_rate_ml_per_h;
    double max_dose_mg;
    double max_volume_ml;
    double concentration_mg_per_ml;
    double delivered_volume_ml;
    double delivered_dose_mg;
    double actual_rate_ml_per_h;
    double sensor_rate_ml_per_h;
    int running;
    int sensor_ok;
    int sensor_stuck;
    double stuck_value;
    uint64_t tick;
    ig_time_us now_us;
    uint32_t noise_state;
    /* Line pressure sensors, in mmHg. Downstream is the patient side of
       the pump, upstream is the bag side. A downstream occlusion shows as
       high pressure; an upstream occlusion (closed clamp, empty or kinked
       bag line) shows as a deep negative pressure. */
    double downstream_pressure_mmhg;
    double upstream_pressure_mmhg;
    /* Uncontrolled gravity flow through the set, in mL/h. It flows whether
       the pump is running or not, unless the anti-free-flow clamp is
       closed. The flow sensor sees it on top of the pumped rate. */
    double free_flow_ml_per_h;
    int clamp_closed;
} ig_pump_t;

#define IG_PUMP_NOMINAL_DOWNSTREAM_MMHG 50.0
#define IG_PUMP_NOMINAL_UPSTREAM_MMHG 0.0

void ig_pump_init(ig_pump_t *p, double set_rate_ml_per_h, double max_rate_ml_per_h, double max_dose_mg, double max_volume_ml, double concentration_mg_per_ml);
void ig_pump_start(ig_pump_t *p);
/* Halt stops the motor and closes the anti-free-flow clamp, so neither
   pumped flow nor gravity flow reaches the patient. Start opens it. */
void ig_pump_halt(ig_pump_t *p);
void ig_pump_tick(ig_pump_t *p, ig_time_us dt_us);
int ig_pump_read_sensor(const ig_pump_t *p, double *out_rate_ml_per_h);
double ig_pump_delivered_volume_ml(const ig_pump_t *p);
double ig_pump_delivered_dose_mg(const ig_pump_t *p);

/* Fault-injection hooks. Used only by the fault injector and tests. */
void ig_pump_set_actual_rate(ig_pump_t *p, double rate_ml_per_h);
void ig_pump_set_sensor_ok(ig_pump_t *p, int ok);
void ig_pump_set_sensor_stuck(ig_pump_t *p, int stuck);
void ig_pump_set_downstream_pressure(ig_pump_t *p, double mmhg);
void ig_pump_set_upstream_pressure(ig_pump_t *p, double mmhg);
void ig_pump_set_free_flow(ig_pump_t *p, double rate_ml_per_h);

/* Flow that really reaches the patient this tick: the pumped rate while
   running, plus any free flow while the clamp is open. */
double ig_pump_effective_flow(const ig_pump_t *p);

#endif
