Sangeeta Sinha | VigilAI Solutions LLC

# InfusionGuard safety case

I built InfusionGuard as an independent safety monitor that sits beside an
infusion pump controller. The controller decides what to pump. The monitor
only watches, and when it sees a hazard it halts the pump, closes the
anti-free-flow clamp, raises an alarm, and writes a hash-chained audit entry.

This document lists the hazards I designed for, how each one is mitigated,
where the mitigation lives in the code, which tests prove it, and how the
system responds. I also list the gaps I know about.

## How the monitor works

- The pump simulation (`src/pump.c`) runs on a 1 ms virtual clock. It models
  the motor rate, a flow sensor with small deterministic noise, downstream and
  upstream line pressure, gravity free flow, and an anti-free-flow clamp.
- The monitor (`src/monitor.c`) runs one safety check per period. The checks
  run in a fixed order and the first breach wins:
  0. latched fault still active
  1. check deadline missed
  1b. occlusion (line pressure)
  2. flow sensor dropout
  3. flow sensor stuck
  4. rate above the pump maximum
  4b. free flow
  5. delivered dose above the maximum
  6. delivered volume above the maximum
- On any breach the monitor calls `ig_pump_halt()`, which stops the motor and
  closes the clamp, then logs one `ALARM` entry through `src/audit.c`.
- On QNX the monitor runs as its own thread at real-time priority 63 and
  talks to the pump thread over Neutrino message passing
  (`src/qnx_platform.c`), so a busy controller cannot starve it. The code also
  asks for an adaptive partition when the SDK has one. QNX SDP 8.0 does not
  ship the adaptive partitioning header, so on 8.0 that call returns -1 and the
  monitor relies on its priority alone.

## Hazards and mitigations

| # | Hazard | Cause I considered | Mitigation | Code | Tests |
|---|---|---|---|---|---|
| H1 | Over-infusion (rate) | Runaway motor, controller bug, wrong rate | Flow sensor rate above max rate halts on the first check | `monitor.c` check 4 | `test_monitor`: `test_rate_high`, `test_halt_stops_pump`; `test_integration`: spike |
| H2 | Over-infusion (total) | Rate slightly high for a long time | Delivered dose and volume limits | `monitor.c` checks 5, 6 | `test_monitor`: `test_dose_high`, `test_volume_high` |
| H3 | Free flow | Set loaded with clamp open, door open, gravity siphon | Flow seen while stopped, or flow above set rate by more than 25%, for 3 checks in a row. Latches. Halt closes the clamp | `monitor.c` check 4b, `pump.c` `ig_pump_halt` | `test_safety`: `test_free_flow_while_stopped`, `test_free_flow_stopped_after_halt`, `test_free_flow_over_command`, `test_free_flow_within_margin`, `test_rate_high_wins_over_free_flow`, `test_stopped_pump_no_false_free_flow`; `test_integration`: free_flow |
| H4 | Under-infusion from downstream occlusion | Kinked or clamped patient line, blocked cannula | Downstream pressure above 300 mmHg for 3 checks in a row. Latches | `monitor.c` check 1b | `test_safety`: `test_downstream_occlusion`, `test_downstream_spike_not_persistent`, `test_occlusion_latches`, `test_custom_thresholds`; `test_integration`: occl_down |
| H5 | Under-infusion from upstream occlusion | Closed roller clamp, empty bag, kinked bag line | Upstream pressure below -100 mmHg for 3 checks in a row. Latches | `monitor.c` check 1b | `test_safety`: `test_upstream_occlusion`; `test_integration`: occl_up |
| H6 | Sensor failure (no reading) | Sensor unplugged, bus fault | Two missed readings in a row halt the pump | `monitor.c` check 2 | `test_monitor`: `test_sensor_dropout`; `test_integration`: dropout |
| H7 | Sensor failure (frozen reading) | Sensor stuck at a plausible value, so a rate fault would be hidden | Five identical readings in a row while running halt the pump. Healthy readings always carry noise | `monitor.c` check 3 | `test_monitor`: `test_sensor_stuck`; `test_integration`: stuck |
| H8 | Monitor itself late | CPU starvation, priority inversion, clock jitter | Gap since the last check above the deadline halts the pump | `monitor.c` check 1, `qnx_platform.c` priority and partition | `test_monitor`: `test_deadline_missed`; `test_integration`: jitter; `test_platform` |
| H9 | Air in line | Empty bag, bad priming | Not implemented yet. See gaps | none | none |
| H10 | Alarm record lost or altered | Log edited after an event | SHA-256 hash chain over every entry, `verify` command | `audit.c`, `sha256.c` | `test_audit`, `test_sha256`, `test_monitor`: `test_audit_on_breach` |

The thresholds are defaults in `src/monitor.h` (`IG_OCCL_DOWNSTREAM_HIGH_MMHG`,
`IG_OCCL_UPSTREAM_LOW_MMHG`, `IG_OCCL_SAMPLES`, `IG_FREE_FLOW_MARGIN`,
`IG_FREE_FLOW_STOPPED_ML_H`, `IG_FREE_FLOW_SAMPLES`). Each one can be changed on
a monitor after `ig_monitor_init()`, so a real pump can set them per drug and
per line set.

I require several samples in a row for occlusion and free flow so that one
noisy pressure or flow reading does not stop a therapy. A rate far above the
pump maximum does not wait: it halts on the first check, because that is the
fastest way to hurt someone.

## Fault-response table

| Alarm | Trigger | Samples needed | Pump action | Clamp | Latches | Audit entry | How it clears |
|---|---|---|---|---|---|---|---|
| `RATE_HIGH` | sensor rate > max rate | 1 | halt | closed | no | one `ALARM` | restart |
| `DOSE_HIGH` | delivered dose > max dose | 1 | halt | closed | no | one `ALARM` | restart |
| `VOLUME_HIGH` | delivered volume > max volume | 1 | halt | closed | no | one `ALARM` | restart |
| `SENSOR_DROPOUT` | no flow reading | 2 | halt | closed | no | one `ALARM` | restart |
| `SENSOR_STUCK` | identical flow reading while running | 5 | halt | closed | no | one `ALARM` | restart |
| `DEADLINE_MISSED` | check gap > deadline | 1 | halt | closed | no | one `ALARM` | restart |
| `OCCLUSION_DOWNSTREAM` | downstream pressure > 300 mmHg | 3 | halt, and re-halt on every check while latched | closed | yes | one `ALARM`, no repeats | `ig_monitor_clear_latch()` then restart |
| `OCCLUSION_UPSTREAM` | upstream pressure < -100 mmHg | 3 | halt, and re-halt on every check while latched | closed | yes | one `ALARM`, no repeats | `ig_monitor_clear_latch()` then restart |
| `FREE_FLOW` | flow while stopped > 0.5 mL/h, or flow > set rate x 1.25 | 3 | halt, and re-halt on every check while latched | closed | yes | one `ALARM`, no repeats | `ig_monitor_clear_latch()` then restart |

Latching means that if anyone restarts the pump without acknowledging the
alarm, the very next check halts it again (`test_occlusion_latches`). In the
demo, the restart step is the acknowledgement and calls
`ig_monitor_clear_latch()`.

## Evidence

- `./run_tests.sh` runs 8 test programs. On Dec 3, 2026 on a Linux host with
  gcc: 8 passed, 889 checks, 0 failed. Output is in RESULTS.md.
- `infusionguard run` injects all seven faults in turn through the real
  two-thread pump and monitor path, and every one ends in the expected alarm
  and a halted pump, with a valid 8-entry audit chain.
- On Dec 4, 2026 I built the same code with qcc from QNX SDP 8.0 and ran it
  on a QNX 8.0 x86_64 target in QEMU: 8 passed, 888 checks, 0 failed. The
  monitor thread got priority 63 (the call returned 0), the Neutrino channel
  test passed, and all seven faults in `test_integration` ended in the
  expected alarm (the healthy control stayed running). I rebuilt and reran it from a clean copy on Dec 5 with the same result. Logs are in qnx-run-logs/. QEMU timings are for comparison,
  not real-time measurements.
- The Linux timing numbers in RESULTS.md come from a Linux host.

## Gaps I know about

- Air in line (H9) is not detected yet. A real pump would add an ultrasonic
  air sensor; the monitor would treat it like occlusion (N samples, latch).
- There is no "rate too low" check on the flow sensor. Under-infusion is
  caught through the occlusion pressure checks, which are its main causes.
- Pressure readings in the simulation carry no noise. Real pressure sensors
  will need a filter and threshold tuning per line set.
- One monitor, one sensor of each kind. A real design would add a second,
  independent channel (for example motor encoder against flow sensor).
- Limitations: I have tested this only in simulation. It has not been
  through clinical validation or regulatory review.
