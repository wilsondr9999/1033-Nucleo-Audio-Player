/**
 * @file    app.c
 * @brief   Application main loop: extension power, USB PD start-up, debug log on LPUART1
 *          (ST-LINK virtual COM port, 115200 8N1).
 */
#include "app.h"
#include <stdio.h>
#include "main.h"
#include "ext_power.h"
#include "usbpd.h"

extern UART_HandleTypeDef hlpuart1;

static usbpd_result_t s_last_result;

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
    case PD_Alert_Pin:
      if (ext_power_is_on())
      {
        usbpd_on_alert();
      }
      break;
    default:
      /* Buttons, encoder switch, card detect and amplifier fault: handled in later steps */
      break;
  }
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
      usbpd_start();
      break;
    case EXT_EVT_OFF:
      printf("[pwr] extension 3V3 off: all extension signals idle\r\n");
      usbpd_stop();
      break;
    default:
      break;
  }

  usbpd_poll();

  usbpd_result_t r = usbpd_result();
  if (r != s_last_result)
  {
    s_last_result = r;
    /* Next steps: show "incompatible supply" on the display, and release TAS_PDN
       (amplifier set-up) only when r == USBPD_RESULT_OK_20V. TAS_PDN stays low for now. */
  }
}
