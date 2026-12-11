# InfusionGuard

An independent safety monitor for an infusion pump, running on QNX 8.0. It watches the pump rate, the delivered dose and volume, the flow sensor, line pressure (occlusion) and free flow. When something is wrong it halts the pump, closes the anti-free-flow clamp and raises an alarm. Occlusion and free-flow alarms latch until someone acknowledges them. Every alarm goes into a hash-chained audit log, so the log can be checked later for tampering. A live dashboard shows the pump, the alarm and the audit log.

This is my entry for the QNX Global Hackathon, category Robotics & Medical.

I am Sangeeta Sinha, a physician-trained founder (MBBS, India) with a cybersecurity and AI/ML background, building VigilAI Solutions LLC. Portfolio: https://vigilai-stack.github.io/portfolio

## QNX build and run at a glance

| | |
|---|---|
| QNX version | QNX Software Development Platform 8.0. The target reports `QNX infusionguard 8.0.0 ... x86pc x86_64` from `uname -a` |
| Target | QNX 8.0 x86_64 virtual machine in QEMU 10.2.1 with KVM (image from `mkqnximage --type=qemu --arch=x86_64`) |
| Toolchain | `qcc -Vgcc_ntox86_64` (GCC 12.2.0) from QNX SDP 8.0, archiver `ntox86_64-ar` |
| Build host | Windows with the SDP in `C:\Users\<you>\qnx800`, QEMU inside WSL Ubuntu. The same commands apply on a Linux host with `source ~/qnx800/qnxsdp-env.sh`; I have run them on Windows only |
| Result on QNX | 8 of 8 test programs pass, 888 checks, 0 failed. The demo halts the pump on an injected rate spike in 5 ticks with 0 missed deadlines |

## Where the QNX connection is

| What | Where |
|---|---|
| Real-time priority: the monitor thread runs at SCHED_FIFO priority 63 | `src/qnx_platform.c`, `ig_platform_set_monitor_priority()`. On the target it returned 0 (`qnx-run-logs/test-results.log`, "set_monitor_priority returned 0") |
| Neutrino message passing between the pump thread and the monitor thread | `src/qnx_platform.c`, `ig_channel_create/send/recv/destroy()`: `ChannelCreate`, `ConnectAttach`, `MsgSend`, `MsgReceive`, `MsgReply`. The round trip is checked in `tests/test_platform.c` |
| Adaptive partitioning through `SchedCtl`, used when the SDK ships `sys/sched_aps.h` | `src/qnx_platform.c`. SDP 8.0 does not ship it, so on 8.0 this call returns -1 and the monitor keeps its priority |
| QNX build | `Makefile.qnx` (qcc, `-lsocket`) |
| QNX image, run at boot, and QEMU launch | `qnx/build-image.sh` (mkqnximage), `qnx/run_on_qnx.sh` (runs on the target), `qnx/run-qemu.sh` |
| Proof of the run on QNX | `qnx-run-logs/qemu-console.log` (the whole serial console, from boot), `qnx-run-logs/test-results.log`, `qnx-run-logs/qnx-run-console.png`, `qnx-run-logs/build.log` |

## Build and run it on QNX

1. Get QNX SDP 8.0 through QNX Everywhere (free for non-commercial use) and install it with the QNX Software Center.
2. Load the QNX environment. Windows (cmd): `C:\Users\<you>\qnx800\qnxsdp-env.bat`. Linux: `source ~/qnx800/qnxsdp-env.sh`.
3. Build for QNX x86_64: `make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64`
4. Build the QNX image with the binaries inside: `bash qnx/build-image.sh`
5. Boot it in QEMU and run everything: `bash qnx/run-qemu.sh`. QEMU must be installed: on Linux or in WSL, `sudo apt install qemu-system-x86`. From Windows: `wsl bash qnx/run-qemu.sh`.

The target runs the 8 test programs and then the demo (fast, then real time) by itself at boot. `qnx/run-qemu.sh` saves the console to `qnx-vm/qemu-console.log`, prints the counts, and ends with `QNX RUN: PASSED` or `QNX RUN: FAILED`. It takes about 45 seconds.

## What I measured on QNX

Run on Dec 4, 2026 (`qnx-run-logs/`). Every test program passes:

| Test program | Checks | Failed |
|---|---|---|
| test_pump | 40 | 0 |
| test_monitor | 261 | 0 |
| test_faults | 95 | 0 |
| test_audit | 33 | 0 |
| test_sha256 | 7 | 0 |
| test_platform | 10 | 0 |
| test_safety | 395 | 0 |
| test_integration | 47 | 0 |
| **Total** | **888** | **0** |

On a Linux host with gcc the same suite has 889 checks, because `test_platform` has one extra Linux-only check. All seven faults in `test_integration` (plus the healthy control case) are detected on QNX and halt the pump:

| Case | Alarm | Ticks to halt | Latency (us) |
|---|---|---|---|
| Healthy | NONE | - | - |
| Sensor dropout | SENSOR_DROPOUT | 5 | 0.062 |
| Rate spike | RATE_HIGH | 5 | 1.474 |
| Stuck sensor | SENSOR_STUCK | 20 | 1.410 |
| Clock jitter | DEADLINE_MISSED | 20 | 0.592 |
| Downstream occlusion, 500 mmHg | OCCLUSION_DOWNSTREAM | 10 | 2.135 |
| Upstream occlusion, -150 mmHg | OCCLUSION_UPSTREAM | 10 | 1.075 |
| Free flow, 60 mL/h extra | FREE_FLOW | 15 | 2.473 |

The scripted demo on QNX injects a rate spike to 400 mL/h (the limit is 200 mL/h) at 10 seconds:

- Fast mode (virtual clock): RATE_HIGH, pump halted in 5 ticks, 2.017 us from check start to halt, 2,600 checks, 0 missed deadlines, audit log valid with 2 entries.
- Real time: RATE_HIGH, pump halted in 5 ticks, 12.138 us, 2,603 checks, 0 missed deadlines, audit log valid with 2 entries.

These are QEMU timings, so they move from run to run and are for comparison, not real-time measurements. When I rebuilt everything from this folder on Dec 5 and ran it again, all 888 checks passed again, with 0 missed deadlines, 1.952 us in fast mode and 2.755 us in real time (`qnx-run-logs/repro-2026-12-05-console.log`).

Latency runs from the start of the monitor check to the pump halt. It does not include the audit file write.

## Run it on a Linux host

This is the quickest way to see the dashboard. You need gcc and make.

```
./run_tests.sh      # builds and runs the 8 test programs, 889 checks
./demo.sh           # builds, runs the scripted demo, verifies the audit log
```

The demo prints the dashboard address, for example `http://127.0.0.1:8080/dashboard/index.html`. Open it in a browser while the demo runs (if port 8080 is busy it uses 8081). You will see:

1. The pump runs healthy for about 10 seconds near 100 mL/h.
2. At 10 seconds a rate spike to about 400 mL/h is injected.
3. The monitor raises RATE_HIGH and halts the pump. The dashboard shows the red alarm banner and the pump as Halted.
4. The halted state holds for 3 seconds, then the demo prints a summary and verifies the audit log.

Other commands: `infusionguard demo --fast` (virtual clock, no waits), `infusionguard verify run/audit.log` (checks the hash chain), `infusionguard run` (continuous run through all seven faults, Ctrl-C to stop).

On QNX the same demo serves the dashboard inside the virtual machine on 127.0.0.1. I have not forwarded that port to the host, so the dashboard views I use come from the Linux host run.

## How it is built

- `src/pump.c`: pump simulation on a 1 ms virtual clock, with a flow sensor, line pressure and an anti-free-flow clamp.
- `src/monitor.c`: one safety check per period, in a fixed order. The first breach wins. Nine alarm types: rate, dose, volume, sensor dropout, sensor stuck, missed deadline, downstream occlusion, upstream occlusion, free flow.
- `src/audit.c`, `src/sha256.c`: hash-chained audit log and the `verify` command.
- `src/qnx_platform.c`: the QNX layer (priority, message passing, adaptive partition). On a Linux host the same calls fall back to pthreads and a socketpair, so the same sources build and test on both.
- `src/http_server.c`, `dashboard/`: the local dashboard server and page.
- About 2,700 lines of C99 in `src/` and about 1,300 lines in `tests/`.

The safety case maps every hazard to the code and the tests that cover it: `docs/SAFETY_CASE.md`. Porting notes and what I changed for QNX: `docs/QNX_PORTING.md`. Full test output: `RESULTS.md`.

## Known limits

- Opening an audit log truncates it and starts a fresh chain. There is no way to reopen a log and keep appending.
- Latency excludes the audit write.
- QNX timings come from QEMU. Use them to compare runs.
- QNX SDP 8.0 has no adaptive partitioning scheduler, so the partition call returns -1 there.
- Air in line is not detected yet. The safety case lists this and the other gaps I know about.
- The dashboard server listens on 127.0.0.1 only. It is a local demo server.

## Files

```
Makefile, Makefile.qnx
demo.sh, run_tests.sh
src/       C sources and headers
tests/     8 test programs
dashboard/ page, script, styles, images
qnx/       build-image.sh, run-qemu.sh, run_on_qnx.sh
qnx-run-logs/  build, image, console and test logs from the QNX run
docs/      SAFETY_CASE.md, QNX_PORTING.md
RESULTS.md, LICENSE
```

## License

MIT. See LICENSE.
