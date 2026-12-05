/* timer.h - PIT timer: the heartbeat of pre-emptive scheduling
 *
 * Author: Shuvo Dip (Core Scheduler: context switch + Round Robin)
 */
#ifndef TIMER_H
#define TIMER_H

#include "types.h"

#define TIMER_HZ 100                   /* 100 ticks per second = 10 ms per tick */

void     timer_init(uint32_t hz);
uint32_t timer_ticks(void);            /* ticks since boot */
void     timer_wait(uint32_t ticks);   /* busy-wait (keeps the CPU busy) */

#endif
