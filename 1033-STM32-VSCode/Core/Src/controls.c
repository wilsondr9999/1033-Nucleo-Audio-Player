/**
 * @file    controls.c
 * @brief   Encoder volume and brightness (bring-up stage 6, 2026-12-28).
 *
 * Bourns PEC11R-4220F-S0024: 24 pulses and 24 detents per turn, so one quadrature cycle
 * (4 timer counts) per detent. The count is read in the main loop; whole detents are used
 * and the remainder kept. With the extension board off the encoder pull-ups are unpowered
 * and the inputs float, so the count is ignored and resynchronised at power-on.
 *
 * Behaviour (Claude's suggestions in the pin plan; the scheme rotate = volume,
 * press = brightness is the user's):
 *  - volume: 1 dB per detent, CONTROLS_VOL_MIN_HALF_DB to CONTROLS_VOL_CAP_HALF_DB
 *  - press: brightness mode, 10 levels on a gamma 2.2 curve between a minimum and the
 *    80 % backlight cap; press again or 5 s without turning returns to volume
 *  - the level is shown on the top line of the playback screen for a moment
 *  - both are saved in flash a few seconds after the last change (settings.c)
 */
#include "controls.h"
#include <stdio.h>
#include "main.h"
#include "ext_power.h"
#include "player.h"
#include "settings.h"
#include "tas5825p.h"
#include "ui.h"

extern TIM_HandleTypeDef htim2;

#define COUNTS_PER_DETENT          4
#define CONTROLS_ENC_INVERT        0       /* set to 1 if clockwise turns the volume down */
#define CONTROLS_VOL_STEP_HALF_DB  2       /* 1 dB per detent */
#define CONTROLS_VOL_MIN_HALF_DB   (-120)  /* -60 dB */
#define CONTROLS_VOL_CAP_HALF_DB   (-12)   /* -6 dB: maximum-volume cap (Claude's choice, adjustable) */
#define BRIGHT_MODE_TIMEOUT_MS     5000u
#define OVERLAY_MS                 2000u
#define SWITCH_LOCKOUT_MS          250u

/* gamma 2.2 between 3 % and 80 % duty: 3 + 77 x (level / 10)^2.2, rounded */
static const uint8_t BRIGHT_PCT[CONTROLS_BRIGHT_LEVELS] = { 4, 5, 9, 13, 20, 28, 38, 50, 64, 80 };

typedef enum { MODE_VOLUME, MODE_BRIGHTNESS } mode_t;

static mode_t        s_mode;
static bool          s_powered;
static uint32_t      s_last_cnt;
static volatile bool s_switch_flag;
static uint32_t      s_switch_tick;
static uint32_t      s_activity_tick;
static bool          s_overlay;
static uint32_t      s_overlay_tick;

static uint8_t clamp_level(int v)
{
  return (uint8_t)(v < 1 ? 1 : (v > (int)CONTROLS_BRIGHT_LEVELS ? (int)CONTROLS_BRIGHT_LEVELS : v));
}

static int16_t clamp_vol(int v)
{
  return (int16_t)(v < CONTROLS_VOL_MIN_HALF_DB ? CONTROLS_VOL_MIN_HALF_DB :
                   (v > CONTROLS_VOL_CAP_HALF_DB ? CONTROLS_VOL_CAP_HALF_DB : v));
}

uint8_t controls_backlight_pct(void)
{
  return BRIGHT_PCT[clamp_level(settings_get()->bright_level) - 1u];
}

static bool playback_screen(void)
{
  const player_state_t st = player_state();
  return st == PLAYER_PLAYING || st == PLAYER_PAUSED;
}

static void show(uint32_t now)
{
  char txt[24];
  const settings_t *s = settings_get();
  if (s_mode == MODE_BRIGHTNESS)
  {
    snprintf(txt, sizeof txt, "Brightness %u/%u", s->bright_level, (unsigned)CONTROLS_BRIGHT_LEVELS);
  }
  else
  {
    snprintf(txt, sizeof txt, "Volume %d dB", s->vol_half_db / 2);
  }
  if (playback_screen())
  {
    ui_header(txt, s_mode == MODE_BRIGHTNESS ? LCD_CYAN : LCD_YELLOW);
    s_overlay = true;
    s_overlay_tick = now;
  }
}

void controls_init(void)
{
  settings_init();
  settings_t s = *settings_get();
  s.vol_half_db = clamp_vol(s.vol_half_db);
  s.bright_level = clamp_level(s.bright_level);
  (void)tas_set_volume(s.vol_half_db);   /* stored; written when the amplifier starts */
  ui_set_backlight(BRIGHT_PCT[s.bright_level - 1u]);
  HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
  s_mode = MODE_VOLUME;
}

void controls_power_on(void)
{
  s_powered = true;
  s_last_cnt = __HAL_TIM_GET_COUNTER(&htim2);
  s_switch_flag = false;
  s_mode = MODE_VOLUME;
  s_overlay = false;
}

void controls_power_off(void)
{
  s_powered = false;
  s_switch_flag = false;
  s_mode = MODE_VOLUME;
  s_overlay = false;
}

void controls_on_switch(void)
{
  s_switch_flag = true;
}

void controls_poll(uint32_t now)
{
  settings_poll();
  if (!s_powered)
  {
    return;
  }

  if (s_switch_flag)
  {
    s_switch_flag = false;
    if (now - s_switch_tick >= SWITCH_LOCKOUT_MS)
    {
      s_switch_tick = now;
      s_activity_tick = now;
      s_mode = (s_mode == MODE_VOLUME) ? MODE_BRIGHTNESS : MODE_VOLUME;
      printf("[ctl] %s mode\r\n", s_mode == MODE_BRIGHTNESS ? "brightness" : "volume");
      show(now);
    }
  }

  const uint32_t cnt = __HAL_TIM_GET_COUNTER(&htim2);
  int32_t detents = (int32_t)(cnt - s_last_cnt) / COUNTS_PER_DETENT;
  if (detents != 0)
  {
    s_last_cnt += (uint32_t)(detents * COUNTS_PER_DETENT);
#if CONTROLS_ENC_INVERT
    detents = -detents;
#endif
    s_activity_tick = now;
    settings_t s = *settings_get();
    if (s_mode == MODE_BRIGHTNESS)
    {
      s.bright_level = clamp_level((int)s.bright_level + detents);
      ui_set_backlight(BRIGHT_PCT[s.bright_level - 1u]);
      printf("[ctl] brightness %u/%u (%u %%)\r\n", s.bright_level, (unsigned)CONTROLS_BRIGHT_LEVELS,
             BRIGHT_PCT[s.bright_level - 1u]);
    }
    else
    {
      s.vol_half_db = clamp_vol((int)s.vol_half_db + detents * CONTROLS_VOL_STEP_HALF_DB);
      (void)tas_set_volume(s.vol_half_db);
      printf("[ctl] volume %d dB\r\n", s.vol_half_db / 2);
    }
    settings_set(&s);
    show(now);
  }

  if (s_mode == MODE_BRIGHTNESS && now - s_activity_tick >= BRIGHT_MODE_TIMEOUT_MS)
  {
    s_mode = MODE_VOLUME;
    printf("[ctl] volume mode (timeout)\r\n");
    show(now);
  }
  if (s_overlay && s_mode == MODE_VOLUME && now - s_overlay_tick >= OVERLAY_MS)
  {
    s_overlay = false;
    if (playback_screen())
    {
      ui_header("Now playing", LCD_GREY);
    }
  }
}
