# InfusionGuard on QNX 8.0: run results

Sangeeta Sinha | VigilAI Solutions LLC | Dec 4, 2026 (reproduced Dec 5, 2026)

I cross-compiled InfusionGuard with QNX SDP 8.0 and ran the full test suite and the demo on a QNX 8.0 x86_64 target.

## Setup

- Toolchain: `qcc -Vgcc_ntox86_64` (GCC 12.2.0), QNX SDP 8.0 on Windows.
- Build: `make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64`
- Target: QNX 8.0.0 x86_64 image from `mkqnximage --type=qemu --arch=x86_64`, booted in QEMU 10.2.1 with KVM (inside WSL Ubuntu). `uname -a` on the target: `QNX infusionguard 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64`
- The binaries and dashboard sit in `/data/home/root/ig` on the target, and `run_on_qnx.sh` runs them at boot.

## Results (Dec 4, 2026 run)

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

8 of 8 test programs pass. The Linux run counts 889 because `test_platform` has one extra Linux-only check.

Demo on QNX:

| Mode | Alarm | Ticks to halt | Check-to-halt latency | Checks run | Missed deadlines | Audit chain |
|---|---|---|---|---|---|---|
| Fast (virtual clock) | RATE_HIGH | 5 | 2.017 us | 2600 | 0 | valid, 2 entries |
| Real time | RATE_HIGH | 5 | 12.138 us | 2603 | 0 | valid, 2 entries |

All seven faults in `test_integration` (sensor dropout, rate spike, stuck sensor, clock jitter, downstream and upstream occlusion, free flow) are detected on QNX and halt the pump, and the healthy control case stays running.

QNX-specific behaviour seen on the target:

- `ig_platform_set_monitor_priority()` returns 0, so the monitor thread runs at SCHED_FIFO priority 63.
- The pump-to-monitor channel uses Neutrino `MsgSend`/`MsgReceive`, and the round-trip test passes.
- `ig_platform_adaptive_partition()` returns -1, because QNX SDP 8.0 does not ship the adaptive partitioning scheduler.

QEMU timings are for comparison between runs, not real-time measurements.

## Reproduced Dec 5, 2026

I copied this folder to a clean location, built it with `make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64` and `bash qnx/build-image.sh`, and booted it with `bash qnx/run-qemu.sh`. The same 8 test programs passed, 888 checks, 0 failed. The demo halted in 5 ticks with 0 missed deadlines in both modes (1.952 us fast, 2.755 us real time, 2,602 checks each). The latency and the check count change a little from run to run. `repro-2026-12-05-console.log` has the console.

## Files

- `build.log`: the qcc build (Dec 4).
- `mkqnximage.log`: the QNX image build (Dec 4).
- `qemu-console.log`: the complete serial console of the Dec 4 run, from boot to the end.
- `test-results.log`: the test and demo section of that console.
- `qnx-run-console.png`: a picture of the console output.
- `repro-2026-12-05-console.log`: the console of the Dec 5 rerun.

## Run it again

```
C:\Users\<you>\qnx800\qnxsdp-env.bat
make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64
bash qnx/build-image.sh
wsl bash qnx/run-qemu.sh
```
