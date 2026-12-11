Sangeeta Sinha | VigilAI Solutions LLC

# QNX 8.0 porting notes

I keep InfusionGuard in portable C99 plus POSIX.1-2008 so the same source
builds on a Linux host with gcc and on QNX SDP 8.0 with qcc. This file lists
what I checked and what still needs a real QNX build to confirm.

## What I checked on Dec 3, 2026

- Every file in `src/` compiles with `gcc -std=c99 -pedantic -Wall -Wextra`
  with no warnings, both as shipped and with the `_DEFAULT_SOURCE` lines
  removed (so nothing depends on glibc extensions).
- The safety core (`pump.c`, `monitor.c`, `faults.c`, `audit.c`,
  `sha256.c`) uses only C99 headers: `stdint.h`, `stddef.h`, `stdio.h`,
  `string.h`, `inttypes.h`. No OS calls at all, apart from
  `ig_monotonic_ns()` which lives in `qnx_platform.c`.
- The new occlusion and free-flow code adds no OS calls. It is plain
  arithmetic on the pump state, so it behaves the same on QNX.
- No Linux-only APIs are used anywhere: no `epoll`, `eventfd`, `timerfd`,
  `signalfd`, `inotify`, `prctl`, `sched_setaffinity`, `accept4`,
  `SOCK_CLOEXEC`, `MSG_NOSIGNAL` or `__linux__` checks.

## Platform-specific code, all in `src/qnx_platform.c`

| Feature | QNX 8.0 path (`__QNX__`) | Host fallback |
|---|---|---|
| Monotonic clock | `clock_gettime(CLOCK_MONOTONIC)` (POSIX, same on both) | same |
| Monitor priority | `pthread_setschedparam`, `SCHED_FIFO`, priority 63 | same call, priority 80; returns -1 without privilege |
| Adaptive partition | `SchedCtl(SCHED_APS_CREATE_PARTITION / SCHED_APS_JOIN_PARTITION)` | returns -1 |
| Pump to monitor channel | `ChannelCreate`, `ConnectAttach`, `MsgSend`, `MsgReceive`, `MsgReply` | `socketpair(AF_UNIX)` |

## Things I watched in the first QNX build

1. **`_DEFAULT_SOURCE`** in `demo.c` and `http_server.c` is a glibc macro.
   QNX ignores it, which is fine, since the files build without it. If qcc
   hides a POSIX name, add `_QNX_SOURCE` under `#ifdef __QNX__`.
2. **Sockets library.** The dashboard server (`http_server.c`) uses
   `socket`, `bind`, `listen`, `accept`, `setsockopt(SO_REUSEADDR)`. On QNX
   these live in `libsocket`, which `Makefile.qnx` already links with
   `-lsocket`.
3. **Adaptive partition structs.** QNX SDP 8.0 has no `sys/sched_aps.h`, so
   there are no APS structs to check. The code includes the header only when
   it exists. On 8.0 the adaptive partition call returns -1.
4. **Priority 63.** It worked on the first QNX run: `ig_platform_set_monitor_priority()`
   returned 0 on the target, where the demo and tests run as root. A
   non-root process needs the right ability (`procmgr_ability`). If the call
   fails, the demo prints the -1 return value and keeps running at normal priority.
5. **Paths.** The tests write audit logs under `/tmp`, and the demo writes
   `run/` in the working directory. The QEMU image from `mkqnximage` has a
   writable `/tmp`. Run the demo from a writable directory.
6. **`signal(SIGPIPE, SIG_IGN)`** is POSIX and works on QNX.
7. **`rename()` for the status file** is atomic on QNX filesystems as well,
   so the dashboard never reads a half-written file.

## First QNX build and run, Dec 4, 2026

I built everything with qcc (GCC 12.2) from QNX SDP 8.0 on Windows:
`make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64`.
Two changes were needed:

1. **No `sys/sched_aps.h` in SDP 8.0.** QNX 8.0 does not ship the adaptive
   partitioning scheduler. `qnx_platform.c` now includes the header only when
   `__has_include` finds it; otherwise `ig_platform_adaptive_partition()`
   returns -1 on QNX too, and the monitor keeps its SCHED_FIFO priority.
2. **No `-lpthread` on QNX.** Pthreads are part of libc, so `Makefile.qnx`
   links only `-lsocket`.

The target was a QNX 8.0 x86_64 image from `mkqnximage --type=qemu`, booted
in QEMU 10.2 with KVM (inside WSL Ubuntu). The test binaries, the demo and the
dashboard files were placed in the image's data partition and run at boot by
`run_on_qnx.sh`. Results (all in `qnx-run-logs/`):

- 8 of 8 test binaries pass, 888 checks, 0 failed. The Linux run has 889
  because `test_platform` has one Linux-only check (`rc == -1` for APS).
- `set_monitor_priority` returns 0 on QNX: the monitor really runs at
  SCHED_FIFO 63. The Neutrino channel round trip passes.
- Demo, fast mode: RATE_HIGH halt in 5 ticks, 2.017 us check-to-halt,
  2600 checks, 0 missed deadlines, audit chain valid.
- Demo, real time: RATE_HIGH halt in 5 ticks, 12.138 us check-to-halt,
  2603 checks, 0 missed deadlines, audit chain valid.

QEMU timings are comparisons only, not real-time measurements.