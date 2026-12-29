/**
 * @file    app.c
 * @brief   Application main loop: extension power, display, USB PD start-up, SD card,
 *          WAV playback and buttons. Debug log on LPUART1 (ST-LINK virtual COM port,
 *          115200 8N1).
 *
 * Playback runs only while the extension 3V3 is up, the USB PD contract is 20 V / 2.5 A
 * and the SD card holds audio files; TAS_PDN stays low otherwise.
 */
#include "app.h"
#include <stdbool.h>
#include <stdio.h>
#include "main.h"
#include "ext_power.h"
#include "media.h"
#include "player.h"
#include "st7735.h"
#include "ui.h"
#include "controls.h"
#include "usbpd.h"

#define BUTTON_LOCKOUT_MS 250u   /* ignore further presses this long (RC debounce is on the board) */

extern UART_HandleTypeDef hlpuart1;

static usbpd_result_t s_last_result;
static volatile bool  s_btn_play;
static volatile bool  s_btn_next;
static volatile bool  s_amp_fault;
static uint32_t       s_btn_tick;

/* printf goes to LPUART1 through syscalls.c _write() */
int __io_putchar(int ch)
{
  uint8_t c = (uint8_t)ch;
  HAL_UART_Transmit(&hlpuart1, &c, 1, 10);
  return ch;
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (!ext_power_is_on() && GPIO_Pin != PWR_Sense_Pin)
  {
    return;   /* inputs from an unpowered extension board mean nothing */
  }
  switch (GPIO_Pin)
  {
    case PWR_Sense_Pin:  ext_power_on_edge();    break;
    case SD_CardDet_Pin: media_on_card_detect(); break;
    case PD_Alert_Pin:   usbpd_on_alert();       break;
    case BTN_Play_Pin:   s_btn_play = true;      break;
    case BTN_Next_Pin:   s_btn_next = true;      break;
    case Aud_FAULT_Pin:  s_amp_fault = true;     break;
    case ENC_SW_Pin:     controls_on_switch();   break;
    default:
      break;
  }
}

static bool playback_allowed(void)
{
  return ext_power_is_on() && s_last_result == USBPD_RESULT_OK_20V &&
         media_state() == MEDIA_READY && media_track_count() > 0u;
}

static void show_status(void)
{
  ui_show_supply(s_last_result, usbpd_contract());
  if (s_last_result == USBPD_RESULT_OK_20V)
  {
    ui_sd_status(media_state(), media_track_count());
  }
}

static void buttons_poll(uint32_t now)
{
  if (!s_btn_play && !s_btn_next)
  {
    return;
  }
  const bool play = s_btn_play, next = s_btn_next;
  s_btn_play = s_btn_next = false;
  if (now - s_btn_tick < BUTTON_LOCKOUT_MS)
  {
    return;
  }
  s_btn_tick = now;
  if (!playback_allowed())
  {
    return;
  }
  if (play)
  {
    player_toggle_pause();
  }
  else if (next)
  {
    player_next();
  }
}

void app_init(void)
{
  ext_power_init();
  printf("\r\n1033 STM32 Audio: firmware start, waiting for extension 3V3\r\n");
  controls_init();
  s_last_result = USBPD_RESULT_NONE;
}

void app_poll(void)
{
  switch (ext_power_poll())
  {
    case EXT_EVT_ON:
      printf("[pwr] extension 3V3 on\r\n");
      ui_power_up();
      printf("[lcd] %s\r\n", lcd_ready() ? "display ready" : "display init failed (3V3 lost)");
      usbpd_start();
      media_power_on();
      controls_power_on();
      break;
    case EXT_EVT_OFF:
      printf("[pwr] extension 3V3 off: all extension signals idle\r\n");
      player_power_lost();
      lcd_off();
      usbpd_stop();
      media_power_off();
      controls_power_off();
      s_btn_play = s_btn_next = s_amp_fault = false;
      break;
    default:
      break;
  }

  usbpd_poll();
  if (usbpd_no_answer() && ext_power_is_on() && ext_power_force_off())
  {
    /* VBUS is gone but the 3V3 sense still reads high: the I/O lines (SD card, display)
       are holding the rail up. Idle everything so it can collapse (bring-up 2026-12-28). */
    printf("[pwr] STUSB4500 not answering with 3V3 sense high: back-powering suspected, all extension signals idle\r\n");
    player_power_lost();   /* same clean-up as EXT_EVT_OFF */
    lcd_off();
    usbpd_stop();
    media_power_off();
    controls_power_off();
    s_btn_play = s_btn_next = s_amp_fault = false;
  }
  media_poll();

  const uint32_t now = HAL_GetTick();
  const usbpd_result_t r = usbpd_result();
  const bool media_change = media_changed();
  if (r != s_last_result || media_change)
  {
    const bool was_allowed = (player_state() == PLAYER_PLAYING || player_state() == PLAYER_PAUSED);
    s_last_result = r;
    if (!playback_allowed())
    {
      if (was_allowed)
      {
        if (ext_power_is_on() && media_state() != MEDIA_READY)
        {
          player_card_removed();  /* no file to close; amplifier shut down properly */
        }
        else
        {
          player_stop();
        }
      }
      if (r != USBPD_RESULT_NONE)
      {
        show_status();
      }
    }
    else if (!was_allowed)
    {
      show_status();
      player_start();
    }
  }

  if (s_amp_fault)
  {
    s_amp_fault = false;
    player_on_fault();
  }
  buttons_poll(now);
  controls_poll(now);
  player_poll();
}
