/**
 * @file    settings.h
 * @brief   Volume and brightness kept in the last flash page (bank 2), restored at start-up.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>

typedef struct
{
  int16_t vol_half_db;   /* TAS5825P digital volume, dB x 2 */
  uint8_t bright_level;  /* backlight level 1..CONTROLS_BRIGHT_LEVELS */
} settings_t;

void              settings_init(void);                 /* read the last record, or defaults */
const settings_t *settings_get(void);
void              settings_set(const settings_t *s);   /* saved a few seconds after the last change */
void              settings_poll(void);                 /* call from the main loop */

#endif /* SETTINGS_H */
