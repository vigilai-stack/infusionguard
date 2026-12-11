/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "pump.h"
#include "faults.h"

static void make_pump(ig_pump_t *p)
{
    ig_pump_init(p, 100.0, 200.0, 1000.0, 1000.0, 1.0);
    ig_pump_start(p);
}

static void tick_n(ig_pump_t *p, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        ig_pump_tick(p, IG_TICK_US);
    }
}

int main(void)
{
    ig_pump_t p;
    ig_fault_t f;
    double v0, v1, v2;
    int i, saw_change;

    /* Arm stores the fault and it is active only inside its window. */
    {
        ig_fault_kind_t kinds[4] = { IG_FAULT_SENSOR_DROPOUT, IG_FAULT_RATE_SPIKE,
                                     IG_FAULT_STUCK_SENSOR, IG_FAULT_CLOCK_JITTER };
        for (i = 0; i < 4; i++) {
            ig_fault_arm(&f, kinds[i], 10000, 5000, 400.0);
            IG_CHECK(f.kind == kinds[i]);
            IG_CHECK(f.start_us == 10000);
            IG_CHECK(f.duration_us == 5000);
            IG_CHECK(f.magnitude == 400.0);
            IG_CHECK(f.active == 0);
            IG_CHECK(!ig_fault_active(&f, 9999));
            IG_CHECK(ig_fault_active(&f, 10000));
            IG_CHECK(ig_fault_active(&f, 14999));
            IG_CHECK(!ig_fault_active(&f, 15000));
            IG_CHECK(!ig_fault_active(&f, 20000));
        }
        ig_fault_arm(&f, IG_FAULT_NONE, 10000, 5000, 0.0);
        IG_CHECK(!ig_fault_active(&f, 12000));
    }

    /* Dropout: sensor reads fail while active, work again after. */
    make_pump(&p);
    tick_n(&p, 10);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 1);
    ig_fault_arm(&f, IG_FAULT_SENSOR_DROPOUT, 10000, 50000, 0.0);
    ig_fault_apply(&f, &p, 9000);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 1);
    IG_CHECK(p.sensor_ok == 1);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(f.active == 1);
    IG_CHECK(p.sensor_ok == 0);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 0);
    ig_fault_apply(&f, &p, 59999);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 0);
    ig_fault_apply(&f, &p, 60000);
    IG_CHECK(f.active == 0);
    IG_CHECK(p.sensor_ok == 1);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 1);

    /* Spike: actual rate becomes the magnitude, then returns. */
    make_pump(&p);
    tick_n(&p, 5);
    IG_CHECK(p.actual_rate_ml_per_h == 100.0);
    ig_fault_arm(&f, IG_FAULT_RATE_SPIKE, 10000, 50000, 400.0);
    ig_fault_apply(&f, &p, 9000);
    IG_CHECK(p.actual_rate_ml_per_h == 100.0);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(p.actual_rate_ml_per_h == 400.0);
    ig_fault_apply(&f, &p, 30000);
    IG_CHECK(p.actual_rate_ml_per_h == 400.0);
    ig_fault_apply(&f, &p, 60000);
    IG_CHECK(p.actual_rate_ml_per_h == 100.0);

    /* Stuck: sensor freezes at the reading from the fault start, then frees. */
    make_pump(&p);
    tick_n(&p, 5);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 1);
    ig_fault_arm(&f, IG_FAULT_STUCK_SENSOR, 10000, 100000, 0.0);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(f.active == 1);
    IG_CHECK(f.frozen_value == v0);
    IG_CHECK(p.sensor_stuck == 1);
    for (i = 0; i < 5; i++) {
        ig_pump_tick(&p, IG_TICK_US);
        ig_fault_apply(&f, &p, 11000 + (ig_time_us)i * 1000);
        IG_CHECK(ig_pump_read_sensor(&p, &v1) == 1);
        IG_CHECK(v1 == v0);
    }
    ig_fault_apply(&f, &p, 110000);
    IG_CHECK(p.sensor_stuck == 0);
    saw_change = 0;
    v1 = 0.0;
    for (i = 0; i < 5; i++) {
        ig_pump_tick(&p, IG_TICK_US);
        IG_CHECK(ig_pump_read_sensor(&p, &v2) == 1);
        if (i > 0 && v2 != v1) {
            saw_change = 1;
        }
        v1 = v2;
    }
    IG_CHECK(saw_change);

    /* Jitter: delay only while active, pump untouched. */
    make_pump(&p);
    tick_n(&p, 5);
    ig_fault_arm(&f, IG_FAULT_CLOCK_JITTER, 10000, 50000, 20000.0);
    IG_CHECK(ig_fault_jitter_delay_us(&f) == 0);
    ig_fault_apply(&f, &p, 9000);
    IG_CHECK(ig_fault_jitter_delay_us(&f) == 0);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(ig_fault_jitter_delay_us(&f) == 20000);
    IG_CHECK(p.actual_rate_ml_per_h == 100.0);
    IG_CHECK(p.sensor_ok == 1);
    IG_CHECK(p.sensor_stuck == 0);
    ig_fault_apply(&f, &p, 60000);
    IG_CHECK(ig_fault_jitter_delay_us(&f) == 0);

    /* Clear restores at once, even mid-window. */
    make_pump(&p);
    ig_fault_arm(&f, IG_FAULT_SENSOR_DROPOUT, 10000, 50000, 0.0);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 0);
    ig_fault_clear(&f, &p);
    IG_CHECK(f.active == 0);
    IG_CHECK(ig_pump_read_sensor(&p, &v0) == 1);
    make_pump(&p);
    ig_fault_arm(&f, IG_FAULT_RATE_SPIKE, 10000, 50000, 400.0);
    ig_fault_apply(&f, &p, 10000);
    IG_CHECK(p.actual_rate_ml_per_h == 400.0);
    ig_fault_clear(&f, &p);
    IG_CHECK(p.actual_rate_ml_per_h == 100.0);

    /* Names. */
    IG_CHECK_MSG(ig_fault_name(IG_FAULT_NONE) != NULL, "name NONE");
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_NONE), "NONE") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_SENSOR_DROPOUT), "SENSOR_DROPOUT") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_RATE_SPIKE), "RATE_SPIKE") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_STUCK_SENSOR), "STUCK_SENSOR") == 0);
    IG_CHECK(strcmp(ig_fault_name(IG_FAULT_CLOCK_JITTER), "CLOCK_JITTER") == 0);

    (void)v1;
    return ig_test_finish("test_faults");
}
