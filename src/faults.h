/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_FAULTS_H
#define IG_FAULTS_H

#include "common.h"
#include "pump.h"

typedef enum {
    IG_FAULT_NONE = 0,
    IG_FAULT_SENSOR_DROPOUT,
    IG_FAULT_RATE_SPIKE,
    IG_FAULT_STUCK_SENSOR,
    IG_FAULT_CLOCK_JITTER,
    IG_FAULT_OCCLUSION_DOWNSTREAM, /* magnitude: downstream pressure, mmHg */
    IG_FAULT_OCCLUSION_UPSTREAM,   /* magnitude: upstream pressure, mmHg (negative) */
    IG_FAULT_FREE_FLOW             /* magnitude: uncontrolled flow, mL/h */
} ig_fault_kind_t;

typedef struct {
    ig_fault_kind_t kind;
    ig_time_us start_us;
    ig_time_us duration_us;
    double magnitude;
    int active;
    double saved_rate;
    double frozen_value;
    double saved_pressure;
} ig_fault_t;

void ig_fault_arm(ig_fault_t *f, ig_fault_kind_t kind, ig_time_us start_us, ig_time_us duration_us, double magnitude);
void ig_fault_apply(ig_fault_t *f, ig_pump_t *p, ig_time_us now_us);
void ig_fault_clear(ig_fault_t *f, ig_pump_t *p);
int ig_fault_active(const ig_fault_t *f, ig_time_us now_us);

/* Clock jitter: this fault does not touch the pump. While it is active, the
   caller delays the monitor check by ig_fault_jitter_delay_us()
   microseconds. The monitor deadline check catches the delay. */
ig_time_us ig_fault_jitter_delay_us(const ig_fault_t *f);

const char *ig_fault_name(ig_fault_kind_t kind);

#endif
