/**
 * @file    ui.h
 * @brief   Screens on the 160 x 80 display.
 */
#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stdint.h>
#include "media.h"
#include "usbpd.h"
#include "st7735.h"

#define UI_BACKLIGHT_DEFAULT_PCT 50u

void ui_set_backlight(uint8_t percent);   /* remembered for power-up; applied now if the display is on */
void ui_header(const char *text, lcd_color_t colour);  /* top line of the playback screen (left of PAUSED) */

void ui_power_up(void);                    /* display init + "checking supply" screen + backlight */
void ui_show_supply(usbpd_result_t r, const usbpd_contract_t *c);
void ui_sd_status(media_state_t st, uint32_t tracks);   /* bottom line of the Power OK screen */

/* Playback screen for the later steps: title (file name, up to 2 lines), progress bar,
   elapsed time and time remaining. ui_now_playing draws it all; ui_progress redraws
   only the bar and the times. */
void ui_now_playing(const char *title, uint32_t elapsed_s, uint32_t total_s);
void ui_progress(uint32_t elapsed_s, uint32_t total_s);
void ui_paused(bool paused);                 /* "PAUSED" marker on the playback screen */
/* Amplifier die temperature band, centred on the time line: 0 = below 112 C, 1..4 = above
   112 / 122 / 134 / 146 C (TAS5825P over-temperature warning levels). */
void ui_amp_temp(uint8_t level);
void ui_message(const char *title, const char *line, bool error);  /* full-screen message */

#endif /* UI_H */
