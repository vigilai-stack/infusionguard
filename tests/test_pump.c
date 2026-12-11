/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <math.h>
#include "test.h"
#include "pump.h"

#define IG_EPS 1e-12

static int ig_near(double a, double b)
{
    return fabs(a - b) < IG_EPS;
}

int main(void)
{
    ig_pump_t p;
    double v, r1, r2, expected_vol, expected_dose;
    int ok;

    /* Init values. */
    ig_pump_init(&p, 100.0, 200.0, 500.0, 1000.0, 2.0);
    IG_CHECK(ig_near(p.set_rate_ml_per_h, 100.0));
    IG_CHECK(ig_near(p.max_rate_ml_per_h, 200.0));
    IG_CHECK(ig_near(p.max_dose_mg, 500.0));
    IG_CHECK(ig_near(p.max_volume_ml, 1000.0));
    IG_CHECK(ig_near(p.concentration_mg_per_ml, 2.0));
    IG_CHECK(ig_near(p.delivered_volume_ml, 0.0));
    IG_CHECK(ig_near(p.delivered_dose_mg, 0.0));
    IG_CHECK(ig_near(p.actual_rate_ml_per_h, 100.0));
    IG_CHECK(p.running == 0);
    IG_CHECK(p.sensor_ok == 1);
    IG_CHECK(p.sensor_stuck == 0);
    IG_CHECK(p.tick == 0);
    IG_CHECK(p.now_us == 0);
    IG_CHECK(p.noise_state == 0x12345678u);

    /* Start. */
    ig_pump_start(&p);
    IG_CHECK(p.running == 1);
    IG_CHECK(ig_near(p.actual_rate_ml_per_h, 100.0));

    /* One tick advances volume and dose by the exact expected amounts. */
    expected_vol = 100.0 * ((double)IG_TICK_US / 3.6e9);
    expected_dose = expected_vol * 2.0;
    ig_pump_tick(&p, IG_TICK_US);
    IG_CHECK(p.tick == 1);
    IG_CHECK(p.now_us == IG_TICK_US);
    IG_CHECK(ig_near(ig_pump_delivered_volume_ml(&p), expected_vol));
    IG_CHECK(ig_near(ig_pump_delivered_dose_mg(&p), expected_dose));

    /* Two consecutive healthy sensor readings differ (noise), and each
       stays within +/-0.5% of the actual rate. */
    ok = ig_pump_read_sensor(&p, &r1);
    IG_CHECK(ok == 1);
    IG_CHECK(fabs(r1 - 100.0) <= 0.5);
    ig_pump_tick(&p, IG_TICK_US);
    ok = ig_pump_read_sensor(&p, &r2);
    IG_CHECK(ok == 1);
    IG_CHECK(fabs(r2 - 100.0) <= 0.5);
    IG_CHECK(r1 != r2);

    /* Halt stops delivery at once: volume and dose freeze, clock moves on. */
    ig_pump_halt(&p);
    IG_CHECK(p.running == 0);
    IG_CHECK(ig_near(p.actual_rate_ml_per_h, 0.0));
    v = ig_pump_delivered_volume_ml(&p);
    ig_pump_tick(&p, IG_TICK_US);
    IG_CHECK(ig_near(ig_pump_delivered_volume_ml(&p), v));
    IG_CHECK(ig_near(ig_pump_delivered_dose_mg(&p), v * 2.0));
    IG_CHECK(p.tick == 3);
    IG_CHECK(p.now_us == 3 * IG_TICK_US);

    /* A stuck sensor repeats the exact same value across ticks. */
    ig_pump_init(&p, 100.0, 200.0, 500.0, 1000.0, 2.0);
    ig_pump_start(&p);
    ig_pump_tick(&p, IG_TICK_US);
    ig_pump_set_sensor_stuck(&p, 1);
    ok = ig_pump_read_sensor(&p, &r1);
    IG_CHECK(ok == 1);
    ig_pump_tick(&p, IG_TICK_US);
    ig_pump_tick(&p, IG_TICK_US);
    ok = ig_pump_read_sensor(&p, &r2);
    IG_CHECK(ok == 1);
    IG_CHECK(r1 == r2);
    /* Releasing the stuck sensor lets readings move again. */
    ig_pump_set_sensor_stuck(&p, 0);
    ig_pump_tick(&p, IG_TICK_US);
    ok = ig_pump_read_sensor(&p, &r2);
    IG_CHECK(ok == 1);
    IG_CHECK(r1 != r2);

    /* A down sensor returns no reading. */
    ig_pump_set_sensor_ok(&p, 0);
    ok = ig_pump_read_sensor(&p, &r1);
    IG_CHECK(ok == 0);
    ig_pump_set_sensor_ok(&p, 1);
    ok = ig_pump_read_sensor(&p, &r1);
    IG_CHECK(ok == 1);

    /* set_actual_rate changes the delivered amount. */
    ig_pump_init(&p, 100.0, 200.0, 500.0, 1000.0, 2.0);
    ig_pump_start(&p);
    ig_pump_set_actual_rate(&p, 200.0);
    expected_vol = 200.0 * ((double)IG_TICK_US / 3.6e9);
    ig_pump_tick(&p, IG_TICK_US);
    IG_CHECK(ig_near(ig_pump_delivered_volume_ml(&p), expected_vol));
    IG_CHECK(ig_near(ig_pump_delivered_dose_mg(&p), expected_vol * 2.0));

    return ig_test_finish("test_pump");
}
