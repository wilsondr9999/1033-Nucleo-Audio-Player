/**
 * @file    ext_power.h
 * @brief   Extension-board 3V3 sense (EXT_3V3_SENSE on PC2) and the idle/active state of
 *          every signal to the extension board.
 *
 * Power-up rule (1033 Pin Plan): no signal is driven high, and no internal pull-up is
 * enabled, toward the extension board until its 3V3 is present; everything returns to
 * idle when it goes away.
 */
#ifndef EXT_POWER_H
#define EXT_POWER_H

#include <stdbool.h>

typedef enum
{
  EXT_EVT_NONE = 0,
  EXT_EVT_ON,   /* 3V3 has been stable high for EXT_ON_DEBOUNCE_MS */
  EXT_EVT_OFF   /* 3V3 went away */
} ext_event_t;

void        ext_power_init(void);       /* puts every extension signal in its idle state */
ext_event_t ext_power_poll(void);       /* call from the main loop */
bool        ext_power_is_on(void);
bool        ext_power_sense_high(void);  /* raw pin level, for drivers to stop writing at once */
void        ext_power_on_edge(void);    /* call from the PC2 EXTI callback */
bool        ext_power_force_off(void);  /* idle every signal until the sense drops (back-powering);
                                           false if not on, or a forced off already timed out */

#endif /* EXT_POWER_H */
