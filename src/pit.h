/*
 * Bharat OS - 8253/8254 Programmable Interval Timer.
 *
 * Channel 0 of the PIT is wired to IRQ0. We program it to fire at a fixed rate
 * (the kernel "tick"), and the IRQ0 handler bumps a monotonic counter. This is
 * the first live hardware interrupt in the system - everything before it ran
 * with interrupts disabled.
 *
 * The tick counter is the foundation a later scheduler will preempt on, but no
 * scheduling happens here (Stage 2 4/6): we only keep time and prove the IRQ
 * fires.
 */
#ifndef BHARAT_PIT_H
#define BHARAT_PIT_H

#include <stdint.h>

/* Kernel tick rate in Hz (100 Hz => one tick every 10 ms). */
#define PIT_FREQUENCY 100

/* Program PIT channel 0 to raise IRQ0 at `hz` ticks per second. */
void pit_init(uint32_t hz);

/* Advance the tick counter. Called from the IRQ0 handler only. */
void pit_tick(void);

/* Current monotonic tick count since pit_init(). */
uint64_t pit_ticks(void);

#endif /* BHARAT_PIT_H */
