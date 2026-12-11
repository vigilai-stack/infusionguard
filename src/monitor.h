/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_MONITOR_H
#define IG_MONITOR_H

#include "common.h"
#include "pump.h"
#include "audit.h"

typedef enum {
    IG_ALARM_NONE = 0,
    IG_ALARM_RATE_HIGH,
    IG_ALARM_DOSE_HIGH,
    IG_ALARM_VOLUME_HIGH,
    IG_ALARM_SENSOR_DROPOUT,
    IG_ALARM_SENSOR_STUCK,
    IG_ALARM_DEADLINE_MISSED,
    IG_ALARM_OCCLUSION_DOWNSTREAM,
    IG_ALARM_OCCLUSION_UPSTREAM,
    IG_ALARM_FREE_FLOW
} ig_alarm_t;

/* Default thresholds for the occlusion and free-flow checks. Each can be
   changed on the monitor after ig_monitor_init(). */
#define IG_OCCL_DOWNSTREAM_HIGH_MMHG 300.0
#define IG_OCCL_UPSTREAM_LOW_MMHG (-100.0)
#define IG_OCCL_SAMPLES 3
#define IG_FREE_FLOW_MARGIN 0.25
#define IG_FREE_FLOW_STOPPED_ML_H 0.5
#define IG_FREE_FLOW_SAMPLES 3

typedef struct {
    ig_time_us check_period_us;
    ig_time_us deadline_us;
    ig_time_us last_check_us;
    uint64_t checks_run;
    uint64_t missed_deadlines;
    uint64_t alarms_raised;
    uint64_t halts;
    ig_alarm_t last_alarm;
    ig_time_us last_alarm_us;
    double last_latency_us;
    uint64_t last_latency_ns;
    double last_sensor_value;
    int sensor_seen_count;
    int sensor_same_count;
    int sensor_miss_count;

    /* Occlusion: line pressure past a threshold for occl_samples checks
       in a row. */
    double occl_downstream_high_mmhg;
    double occl_upstream_low_mmhg;
    int occl_samples;
    int occl_down_count;
    int occl_up_count;

    /* Free flow: measured flow while the pump is stopped, or measured flow
       above the commanded rate by more than free_flow_margin (a fraction),
       for free_flow_samples checks in a row. */
    double free_flow_margin;
    double free_flow_stopped_ml_h;
    int free_flow_samples;
    int free_flow_count;

    /* Latched safety fault. Occlusion and free flow latch: once raised,
       every later check keeps the pump halted and returns the same alarm
       until ig_monitor_clear_latch() is called (operator acknowledgement). */
    int latched;
    ig_alarm_t latched_alarm;
} ig_monitor_t;

void ig_monitor_init(ig_monitor_t *m, ig_time_us check_period_us, ig_time_us deadline_us);

/* Run one safety check at virtual time now_us. The check, in order:
   1. Deadline: if the gap since the last check exceeds deadline_us, the
      check itself was late. This never fires on the first check.
   2. Sensor dropout: two consecutive checks with no sensor reading.
   3. Stuck sensor: five consecutive identical readings while running.
      Healthy readings always vary a little because of sensor noise.
   4. Rate: sensor rate above the pump maximum rate.
   5. Dose: delivered dose above the maximum dose.
   6. Volume: delivered volume above the maximum volume.
   On any breach the monitor halts the pump, records the wall-clock time
   from the start of the check to the halt in last_latency_ns and
   last_latency_us, writes one audit entry, and returns the alarm.
   Two more checks run between 1 and 2, and after 4:
   1b. Occlusion: downstream pressure above occl_downstream_high_mmhg, or
       upstream pressure below occl_upstream_low_mmhg, for occl_samples
       checks in a row.
   4b. Free flow: flow measured while the pump is stopped, or flow above
       set rate * (1 + free_flow_margin) while running, for
       free_flow_samples checks in a row.
   Occlusion and free flow latch (see ig_monitor_t.latched).
   When several breaches apply at once, the first in the order above wins.
   Returns IG_ALARM_NONE when the check passes. */
ig_alarm_t ig_monitor_check(ig_monitor_t *m, ig_pump_t *p, ig_time_us now_us, ig_audit_t *audit);

/* Operator acknowledgement: clears a latched occlusion or free-flow alarm
   and its sample counters, so the pump may be restarted. */
void ig_monitor_clear_latch(ig_monitor_t *m);

/* 1 if the alarm is one that latches. */
int ig_alarm_latches(ig_alarm_t alarm);

const char *ig_alarm_name(ig_alarm_t alarm);

#endif
