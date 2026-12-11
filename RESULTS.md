Sangeeta Sinha | VigilAI Solutions LLC

# InfusionGuard results

Real output from real runs on this Linux host, Dec 2, 2026. Nothing here is invented. Latency is wall-clock time, so it moves a little each run.

## Fast demo

Command: `/tmp/ig-build/infusionguard demo --fast`

```
dashboard: http://127.0.0.1:8080/dashboard/index.html
monitor thread: ig_platform_set_monitor_priority returned -1
monitor thread: ig_platform_adaptive_partition returned -1
monitor thread: no realtime priority on this host, monitor runs at normal priority
monitor thread: no adaptive partition on this host
InfusionGuard demo (fast mode: virtual clock, no real-time waits)
pump running at 100.0 mL/h (set 100.0, max 200.0)
rate spike to 400.0 mL/h injected at 10 s
ALARM RATE_HIGH, pump halted
latency 1.752 us (check start to halt, audit write not included)
holding the halted state for 3 s so the dashboard shows the alarm
demo summary:
  fault: RATE_SPIKE to 400.0 mL/h at 10 s
  alarm: RATE_HIGH
  ticks from fault start to halt: 5
  latency (check start to halt): 1.752 us
  checks run: 2600, missed deadlines: 0
  audit entries: 2
audit log run/audit.log: OK, chain valid (2 entries)
```

The audit log that run wrote (run/audit.log):

```
0 0 GENESIS log_open 0000000000000000000000000000000000000000000000000000000000000000 9ad858ca5631c4b12bec25a781b8128e93a36c726d9c033469fb480b2245e731
1 10005000 ALARM rate_high_400.18_ml_h 9ad858ca5631c4b12bec25a781b8128e93a36c726d9c033469fb480b2245e731 bcef714d63ae9aa4f79d1d5638144325086fcc9107e1fe7bd6428daa0b1804a5
```

The status file that run left (run/status.json):

```
{"alarm":"RATE_HIGH","audit":[{"detail":"log_open","event":"GENESIS","seq":0,"when_us":0},{"detail":"rate_high_400.18_ml_h","event":"ALARM","seq":1,"when_us":10005000}],"checks_run":2600,"delivered_dose_mg":0.28,"delivered_volume_ml":0.2783,"fault":"RATE_SPIKE","last_latency_us":1.752,"max_dose_mg":1000.0,"max_rate_ml_per_h":200.0,"max_volume_ml":1000.0,"missed_deadlines":0,"now_us":13007000,"rate_ml_per_h":0.00,"running":false,"sensor_ok":true,"set_rate_ml_per_h":100.0,"tick":13007}
```

## Test suite

Command: `./run_tests.sh`

```
PASS test_pump
test_pump: 40 checks, 0 failed
PASS test_monitor
rate_high latency: 48623 ns (48.623 us)
test_monitor: 261 checks, 0 failed
PASS test_faults
test_faults: 95 checks, 0 failed
PASS test_audit
test_audit: 33 checks, 0 failed
PASS test_sha256
test_sha256: 7 checks, 0 failed
PASS test_platform
set_monitor_priority returned -1 (Linux: -1 means no realtime privilege)
adaptive_partition returned -1
test_platform: 11 checks, 0 failed
PASS test_integration
check period 5000 us, deadline 10000 us, fault start 500000 us
healthy | fault=NONE | detected=n/a | alarm=NONE | ticks_to_halt=- | latency_us=- | audit_entries=1 | pump_running=yes
dropout | fault=SENSOR_DROPOUT | detected=yes | alarm=SENSOR_DROPOUT | ticks_to_halt=5 | latency_us=0.080 | audit_entries=2 | pump_running=no
spike | fault=RATE_SPIKE | detected=yes | alarm=RATE_HIGH | ticks_to_halt=5 | latency_us=1.933 | audit_entries=2 | pump_running=no
stuck | fault=STUCK_SENSOR | detected=yes | alarm=SENSOR_STUCK | ticks_to_halt=20 | latency_us=0.922 | audit_entries=2 | pump_running=no
jitter | fault=CLOCK_JITTER | detected=yes | alarm=DEADLINE_MISSED | ticks_to_halt=20 | latency_us=0.330 | audit_entries=2 | pump_running=no
test_integration: 29 checks, 0 failed
----
tests: 7 passed, 0 failed
```

## Integration numbers

From the test run above (check period 5000 us, deadline 10000 us, fault start 500000 us):

| Case | Fault | Detected | Alarm | Ticks to halt | Latency (us) | Audit entries | Pump running after |
|---|---|---|---|---|---|---|---|
| healthy | NONE | n/a | NONE | - | - | 1 | yes |
| dropout | SENSOR_DROPOUT | yes | SENSOR_DROPOUT | 5 | 0.080 | 2 | no |
| spike | RATE_SPIKE | yes | RATE_HIGH | 5 | 1.933 | 2 | no |
| stuck | STUCK_SENSOR | yes | SENSOR_STUCK | 20 | 0.922 | 2 | no |
| jitter | CLOCK_JITTER | yes | DEADLINE_MISSED | 20 | 0.330 | 2 | no |

## Live dashboard check

During a real-time demo run, `run/status.json` was fetched through the dashboard server twice while healthy. The values moved between fetches: tick 2058 to 3438, delivered volume 0.0572 mL to 0.0955 mL, checks run 411 to 687, rate near 100 mL/h, running true, alarm NONE. After the fault, a fetch showed alarm RATE_HIGH, running false, rate 0.00. The dashboard page itself returned HTTP 200, and `run/status.json` returned HTTP 200.

## Continuous run check

Command: `timeout -s INT 45 /tmp/ig-build/infusionguard run`

All four faults in turn, each detected with the right alarm, pump restarted after each:

```
injecting fault: sensor dropout
ALARM SENSOR_DROPOUT, latency 0.310 us, pump halted
pump restarted, running healthy
injecting fault: rate spike to 400 mL/h
ALARM RATE_HIGH, latency 4.126 us, pump halted
pump restarted, running healthy
injecting fault: stuck sensor
ALARM SENSOR_STUCK, latency 4.196 us, pump halted
pump restarted, running healthy
injecting fault: clock jitter, 20 ms check delay
ALARM DEADLINE_MISSED, latency 5.899 us, pump halted
pump restarted, running healthy
fault schedule done. Running healthy until Ctrl-C.
stopping
audit log run/audit.log: OK, chain valid (5 entries)
```

## Normal demo through demo.sh

Command: `./demo.sh` (build, demo, verify). It ran end to end in about 15 seconds and exited 0. The demo part measured latency 4.997 us, 5 ticks to halt, 2,602 checks, 0 missed deadlines, 2 audit entries, chain valid. The verify step printed `audit log run/audit.log: OK, 2 entries, hash chain valid`, and the script printed `dashboard was served at: http://127.0.0.1:8080/dashboard/index.html`.

## QNX build

The sections above are host Linux runs from Dec 2, 2026. The QNX 8.0 build and run are in the section at the end of this file (Dec 4, 2026).


## Dec 3, 2026: occlusion and free-flow faults added

I added downstream and upstream occlusion detection (line pressure past a
threshold for 3 checks in a row) and free-flow detection (flow while the pump
is stopped, or flow more than 25% above the set rate, for 3 checks in a row).
Both latch, halt the pump and close the anti-free-flow clamp. New tests are
in tests/test_safety.c, and test_integration.c has three new cases.

Before: 7 tests, 476 checks, 0 failed. After: 8 tests, 889 checks, 0 failed.

Command: `./run_tests.sh` (Linux host, gcc)

```
PASS test_pump
test_pump: 40 checks, 0 failed
PASS test_monitor
rate_high latency: 11329 ns (11.329 us)
test_monitor: 261 checks, 0 failed
PASS test_faults
test_faults: 95 checks, 0 failed
PASS test_audit
test_audit: 33 checks, 0 failed
PASS test_sha256
test_sha256: 7 checks, 0 failed
PASS test_platform
set_monitor_priority returned -1 (Linux: -1 means no realtime privilege)
adaptive_partition returned -1
test_platform: 11 checks, 0 failed
PASS test_safety
test_safety: 395 checks, 0 failed
PASS test_integration
check period 5000 us, deadline 10000 us, fault start 500000 us
healthy | fault=NONE | detected=n/a | alarm=NONE | ticks_to_halt=- | latency_us=- | audit_entries=1 | pump_running=yes
dropout | fault=SENSOR_DROPOUT | detected=yes | alarm=SENSOR_DROPOUT | ticks_to_halt=5 | latency_us=0.064 | audit_entries=2 | pump_running=no
spike | fault=RATE_SPIKE | detected=yes | alarm=RATE_HIGH | ticks_to_halt=5 | latency_us=0.937 | audit_entries=2 | pump_running=no
stuck | fault=STUCK_SENSOR | detected=yes | alarm=SENSOR_STUCK | ticks_to_halt=20 | latency_us=0.507 | audit_entries=2 | pump_running=no
jitter | fault=CLOCK_JITTER | detected=yes | alarm=DEADLINE_MISSED | ticks_to_halt=20 | latency_us=0.265 | audit_entries=2 | pump_running=no
occl_down | fault=OCCLUSION_DOWNSTREAM | detected=yes | alarm=OCCLUSION_DOWNSTREAM | ticks_to_halt=10 | latency_us=0.627 | audit_entries=2 | pump_running=no
occl_up | fault=OCCLUSION_UPSTREAM | detected=yes | alarm=OCCLUSION_UPSTREAM | ticks_to_halt=10 | latency_us=0.436 | audit_entries=2 | pump_running=no
free_flow | fault=FREE_FLOW | detected=yes | alarm=FREE_FLOW | ticks_to_halt=15 | latency_us=0.560 | audit_entries=2 | pump_running=no
test_integration: 47 checks, 0 failed
----
tests: 8 passed, 0 failed
```

Continuous run (`infusionguard run`, real time, all seven faults through the
pump and monitor threads):

```
injecting fault: sensor dropout
ALARM SENSOR_DROPOUT, latency 0.302 us, pump halted
injecting fault: rate spike to 400 mL/h
ALARM RATE_HIGH, latency 3.418 us, pump halted
injecting fault: stuck sensor
ALARM SENSOR_STUCK, latency 3.202 us, pump halted
injecting fault: clock jitter, 20 ms check delay
ALARM DEADLINE_MISSED, latency 2.240 us, pump halted
injecting fault: downstream occlusion, 500 mmHg
ALARM OCCLUSION_DOWNSTREAM, latency 2.926 us, pump halted
injecting fault: upstream occlusion, -150 mmHg
ALARM OCCLUSION_UPSTREAM, latency 2.841 us, pump halted
injecting fault: free flow, 60 mL/h over the pumped rate
ALARM FREE_FLOW, latency 3.258 us, pump halted
audit log run/audit.log: OK, chain valid (8 entries)
```

(Each alarm was followed by "pump restarted, running healthy".)

## Dec 4, 2026: built with qcc and run on QNX 8.0

I built every source file and test with qcc (QNX SDP 8.0, GCC 12.2) for x86_64 and ran them on a QNX 8.0 x86_64 target in QEMU 10.2.1 with KVM. The target image comes from mkqnximage. A script on the target runs the 8 test programs and then the demo at boot. Result: 8 passed, 0 failed, 888 checks (the Linux run has 889 because test_platform has one Linux-only check). The monitor thread got priority 63 (call returned 0). The adaptive partition call returned -1 because SDP 8.0 does not ship that scheduler. Latency numbers are QEMU timings, for comparison only.

Command: the QEMU boot script (the same one is `qnx/run-qemu.sh` in the public repository). Full console in qnx-run-logs/qemu-console.log. I rebuilt everything from a clean copy and reran it on Dec 5, 2026: same 8 passed, 888 checks, 0 failed (qnx-run-logs/repro-2026-12-05-console.log).

```
InfusionGuard on QNX 8.0 (x86_64, QEMU 10.2.1 with KVM, run Dec 4, 2026 12:24 AM CT)
Image: mkqnximage --type=qemu --arch=x86_64 (QNX SDP 8.0), binaries built with qcc -Vgcc_ntox86_64
Full serial console: qemu-console.log

IG-BEGIN
== uname -a
QNX infusionguard 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
== date
Fri Dec  4 06:24:15 UTC 2026
== test_pump
test_pump: 40 checks, 0 failed
PASS test_pump
== test_monitor
rate_high latency: 6957 ns (6.957 us)
test_monitor: 261 checks, 0 failed
PASS test_monitor
== test_faults
test_faults: 95 checks, 0 failed
PASS test_faults
== test_audit
test_audit: 33 checks, 0 failed
PASS test_audit
== test_sha256
test_sha256: 7 checks, 0 failed
PASS test_sha256
== test_platform
set_monitor_priority returned 0
adaptive_partition returned -1
test_platform: 10 checks, 0 failed
PASS test_platform
== test_safety
test_safety: 395 checks, 0 failed
PASS test_safety
== test_integration
check period 5000 us, deadline 10000 us, fault start 500000 us
healthy | fault=NONE | detected=n/a | alarm=NONE | ticks_to_halt=- | latency_us=- | audit_entries=1 | pump_running=yes
dropout | fault=SENSOR_DROPOUT | detected=yes | alarm=SENSOR_DROPOUT | ticks_to_halt=5 | latency_us=0.062 | audit_entries=2 | pump_running=no
spike | fault=RATE_SPIKE | detected=yes | alarm=RATE_HIGH | ticks_to_halt=5 | latency_us=1.474 | audit_entries=2 | pump_running=no
stuck | fault=STUCK_SENSOR | detected=yes | alarm=SENSOR_STUCK | ticks_to_halt=20 | latency_us=1.410 | audit_entries=2 | pump_running=no
jitter | fault=CLOCK_JITTER | detected=yes | alarm=DEADLINE_MISSED | ticks_to_halt=20 | latency_us=0.592 | audit_entries=2 | pump_running=no
occl_down | fault=OCCLUSION_DOWNSTREAM | detected=yes | alarm=OCCLUSION_DOWNSTREAM | ticks_to_halt=10 | latency_us=2.135 | audit_entries=2 | pump_running=no
occl_up | fault=OCCLUSION_UPSTREAM | detected=yes | alarm=OCCLUSION_UPSTREAM | ticks_to_halt=10 | latency_us=1.075 | audit_entries=2 | pump_running=no
free_flow | fault=FREE_FLOW | detected=yes | alarm=FREE_FLOW | ticks_to_halt=15 | latency_us=2.473 | audit_entries=2 | pump_running=no
test_integration: 47 checks, 0 failed
PASS test_integration
----
IG-TESTS: 8 passed, 0 failed
== infusionguard demo --fast
dashboard: http://127.0.0.1:8080/dashboard/index.html
monitor thread: ig_platform_set_monitor_priority returned 0
monitor thread: ig_platform_adaptive_partition returned -1
monitor thread: no adaptive partition on this host
InfusionGuard demo (fast mode: virtual clock, no real-time waits)
pump running at 100.0 mL/h (set 100.0, max 200.0)
rate spike to 400.0 mL/h injected at 10 s
ALARM RATE_HIGH, pump halted
latency 2.017 us (check start to halt, audit write not included)
holding the halted state for 3 s so the dashboard shows the alarm
demo summary:
  fault: RATE_SPIKE to 400.0 mL/h at 10 s
  alarm: RATE_HIGH
  ticks from fault start to halt: 5
  latency (check start to halt): 2.017 us
  checks run: 2600, missed deadlines: 0
  audit entries: 2
audit log run/audit.log: OK, chain valid (2 entries)
IG-DEMO-FAST-EXIT: 0
== infusionguard verify run/audit.log (fast run)
audit log run/audit.log: OK, 2 entries, hash chain valid
IG-VERIFY-FAST-EXIT: 0
== infusionguard demo (real time)
dashboard: http://127.0.0.1:8080/dashboard/index.html
monitor thread: ig_platform_set_monitor_priority returned 0
monitor thread: ig_platform_adaptive_partition returned -1
monitor thread: no adaptive partition on this host
InfusionGuard demo
pump running at 100.0 mL/h (set 100.0, max 200.0)
rate spike to 400.0 mL/h injected at 10 s
ALARM RATE_HIGH, pump halted
latency 12.138 us (check start to halt, audit write not included)
holding the halted state for 3 s so the dashboard shows the alarm
demo summary:
  fault: RATE_SPIKE to 400.0 mL/h at 10 s
  alarm: RATE_HIGH
  ticks from fault start to halt: 5
  latency (check start to halt): 12.138 us
  checks run: 2603, missed deadlines: 0
  audit entries: 2
audit log run/audit.log: OK, chain valid (2 entries)
IG-DEMO-EXIT: 0
== infusionguard verify run/audit.log (real-time run)
audit log run/audit.log: OK, 2 entries, hash chain valid
IG-VERIFY-EXIT: 0
IG-ALL-DONE
```
