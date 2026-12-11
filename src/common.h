/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_COMMON_H
#define IG_COMMON_H

#include <stdint.h>
#include <stddef.h>

/* Virtual clock: the simulation runs on a virtual clock in microseconds.
   One tick is 1 ms. All logic is deterministic on this clock. Wall-clock
   time is used only to report measured latency. */
typedef uint64_t ig_time_us;
#define IG_TICK_US 1000u
#define IG_US_PER_S 1000000u

#define IG_OK 0
#define IG_ERR -1

#endif
