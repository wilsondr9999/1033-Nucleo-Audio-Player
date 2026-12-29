/**
 * @file    controls.h
 * @brief   Rotary encoder (TIM2 on PA0/PA1) and its push switch (ENC_SW, PB5):
 *          rotate = volume, press = brightness mode (1033 Pin Plan, "Volume and brightness control").
 */
#ifndef CONTROLS_H
#define CONTROLS_H

#include <stdbool.h>
#include <stdint.h>

#define CONTROLS_BRIGHT_LEVELS 10u

void    controls_init(void);          /* start the encoder timer, apply the saved settings */
void    controls_power_on(void);      /* extension 3V3 on: resync the encoder count */
void    controls_power_off(void);
void    controls_on_switch(void);     /* call from the ENC_SW EXTI callback */
void    controls_poll(uint32_t now);  /* call from the main loop */
uint8_t controls_backlight_pct(void); /* duty for the current brightness level */

#endif /* CONTROLS_H */
