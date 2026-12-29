/**
 * @file    app.c
 * @brief   Application main loop: extension power, display, USB PD start-up, debug log on
 *          LPUART1 (ST-LINK virtual COM port, 115200 8N1).
 */
#include "app.h"
#include <stdbool.h>
#include <stdio.h>
#include "main.h"
#include "ext_power.h"
#include "media.h"
#include "st7735.h"
#include "ui.h"
#include "usbpd.h"

/* 1: after a good supply check and with audio files on the SD card, show the playback
   screen with the first file's name and a dummy 3-minute track counting up, to check the
   display before the audio code exists. Set to 0 once playback is in place. */
#ifndef APP_DISPLAY_DEMO
#define APP_DISPLAY_DEMO 1
#endif

#define DEMO_START_DELAY_MS 2000u
#define DEMO_TRACK_S        180u

extern UART_HandleTypeDef hlpuart1;

static usbpd_result_t s_last_result;
static uint32_t       s_result_tick;
static bool           s_demo_running;
static uint32_t       s_demo_shown_s;

/* printf goes to LPUART1 through syscalls.c _write() */
int __io_putchar(int ch)
{
  uint8_t c = (uint8_t)ch;
  HAL_UART_Transmit(&hlpuart1, &c, 1, 10);
  return ch;
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  switch (GPIO_Pin)
  {
    case PWR_Sense_Pin:
      ext_power_on_edge();
      break;
    case SD_CardDet_Pin:
      media_on_card_detect();
      break;
    case PD_Alert_Pin:
      if (ext_power_is_on())
      {
        usbpd_on_alert();
      }
      break;
    default:
      /* Buttons, encoder switch and amplifier fault: handled in later steps */
      break;
  }
}

static void demo_poll(uint32_t now)
{
#if APP_DISPLAY_DEMO
  if (s_last_result != USBPD_RESULT_OK_20V || !lcd_ready() ||
      media_state() != MEDIA_READY || media_track_count() == 0u)
  {
    return;
  }
  const uint32_t since = now - s_result_tick;
  if (since < DEMO_START_DELAY_MS)
  {
    return;
  }
  const uint32_t t = ((since - DEMO_START_DELAY_MS) / 1000u) % (DEMO_TRACK_S + 1u);
  if (!s_demo_running)
  {
    s_demo_running = true;
    s_demo_shown_s = t;
    ui_now_playing(media_first_track(), t, DEMO_TRACK_S);
  }
  else if (t != s_demo_shown_s)
  {
    s_demo_shown_s = t;
    ui_progress(t, DEMO_TRACK_S);
  }
#else
  (void)now;
#endif
}

void app_init(void)
{
  ext_power_init();
  s_last_result = USBPD_RESULT_NONE;
  printf("\r\n1033 STM32 Audio: firmware start, waiting for extension 3V3\r\n");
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
      break;
    case EXT_EVT_OFF:
      printf("[pwr] extension 3V3 off: all extension signals idle\r\n");
      lcd_off();
      usbpd_stop();
      media_power_off();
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
    lcd_off();
    usbpd_stop();
    media_power_off();
  }
  media_poll();

  const uint32_t now = HAL_GetTick();
  usbpd_result_t r = usbpd_result();
  if (r != s_last_result)
  {
    s_last_result = r;
    s_result_tick = now;
    s_demo_running = false;
    if (r != USBPD_RESULT_NONE)
    {
      ui_show_supply(r, usbpd_contract());
      if (r == USBPD_RESULT_OK_20V)
      {
        ui_sd_status(media_state(), media_track_count());
      }
    }
    /* TAS_PDN stays low until the amplifier set-up step; it will be released only
       when r == USBPD_RESULT_OK_20V. */
  }

  if (media_changed())
  {
    if (s_last_result == USBPD_RESULT_OK_20V)
    {
      if (s_demo_running)
      {
        /* back to the supply screen; the demo restarts if files are still there */
        s_demo_running = false;
        s_result_tick = now;
        ui_show_supply(s_last_result, usbpd_contract());
      }
      ui_sd_status(media_state(), media_track_count());
    }
  }

  demo_poll(now);
}
