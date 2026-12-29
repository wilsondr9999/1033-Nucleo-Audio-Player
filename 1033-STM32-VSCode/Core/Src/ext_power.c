/**
 * @file    ext_power.c
 * @brief   Extension-board 3V3 sense and idle/active pin states.
 *
 * Idle (extension 3V3 absent):
 *  - GPIO outputs LCD_CS, LCD_DC, LCD_RST, SD_CS, Aud_PDN driven low.
 *  - SPI1 (LCD_SCK, LCD_MOSI), SPI3 (SD_SCK, SD_MOSI) and I2S2 (Aud_CK, Aud_LRCLK, Aud_SD)
 *    outputs switched from their peripheral to GPIO outputs, low: an SPI data line keeps
 *    the level of the last bit sent, which can be high.
 *  - LCD_PWM (PB6) as a GPIO output, low; TIM4 stopped.
 *  - Internal pull-ups off on the inputs that have an external pull-up to the
 *    extension 3V3 (BTN_Play, BTN_Next, PD_Alert, Aud_FAULT, SD_CardDet, ENC_SW), so the
 *    Nucleo's 3V3 cannot feed the unpowered board through them.
 *  - I2C3 is open-drain and never drives high.
 *
 * Active (extension 3V3 present):
 *  - LCD_CS and SD_CS high (deselected). LCD_RST and Aud_PDN stay low until their
 *    drivers release them.
 *  - SPI1, SPI3 and I2S2 outputs back on their peripherals (same settings as CubeMX).
 *  - Pull-ups back on, as configured in CubeMX.
 *  - I2C3 re-initialised (clears any bus state left from a power loss).
 *  - LCD_PWM back on TIM4_CH1 at 0 % duty: with the inverted polarity the pin sits high,
 *    so the backlight P-FET Q2 is off.
 */
#include "ext_power.h"
#include <stdio.h>
#include "main.h"

#define EXT_ON_DEBOUNCE_MS  50u  /* 3V3 must be stable high this long */
#define EXT_OFF_DEBOUNCE_MS 1u   /* and low this long to count as gone */
#define EXT_FORCED_MAX_MS   1000u /* forced off: give up waiting for the sense to drop after this */

extern I2C_HandleTypeDef hi2c3;
extern TIM_HandleTypeDef htim4;

static bool     s_on;
static bool     s_level;
static uint32_t s_level_since;
static bool     s_forced;        /* forced off, waiting for the sense to drop */
static uint32_t s_forced_since;
static bool     s_force_inhibit; /* a forced off timed out: no more until the sense really drops */

static void set_pull(GPIO_TypeDef *port, uint16_t pin, uint32_t pull)
{
  uint32_t pos = 0;
  while (((uint32_t)pin >> pos) != 1u)
  {
    pos++;
  }
  MODIFY_REG(port->PUPDR, GPIO_PUPDR_PUPD0 << (pos * 2u), pull << (pos * 2u));
}

static void set_input_pulls(uint32_t pull)
{
  set_pull(BTN_Play_GPIO_Port, BTN_Play_Pin, pull);
  set_pull(BTN_Next_GPIO_Port, BTN_Next_Pin, pull);
  set_pull(PD_Alert_GPIO_Port, PD_Alert_Pin, pull);
  set_pull(Aud_FAULT_GPIO_Port, Aud_FAULT_Pin, pull);
  set_pull(SD_CardDet_GPIO_Port, SD_CardDet_Pin, pull);
  set_pull(ENC_SW_GPIO_Port, ENC_SW_Pin, pull);
}

static void pins_low(GPIO_TypeDef *port, uint16_t pins)
{
  GPIO_InitTypeDef g = { 0 };
  HAL_GPIO_WritePin(port, pins, GPIO_PIN_RESET);
  g.Pin = pins;
  g.Mode = GPIO_MODE_OUTPUT_PP;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(port, &g);
}

static void pins_af(GPIO_TypeDef *port, uint16_t pins, uint32_t af, uint32_t speed)
{
  GPIO_InitTypeDef g = { 0 };
  g.Pin = pins;
  g.Mode = GPIO_MODE_AF_PP;
  g.Pull = GPIO_NOPULL;
  g.Speed = speed;
  g.Alternate = af;
  HAL_GPIO_Init(port, &g);
}

static void set_idle(void)
{
  HAL_TIM_PWM_Stop(&htim4, TIM_CHANNEL_1);
  pins_low(LCD_PWM_GPIO_Port, LCD_PWM_Pin);

  /* SPI1 (PA5, PA7), SPI3 (PC10, PC12), I2S2 (PB12, PB13, PB15) */
  pins_low(LCD_SCK_GPIO_Port, LCD_SCK_Pin | LCD_MOSI_Pin);
  pins_low(SD_SCK_GPIO_Port, SD_SCK_Pin | SD_MOSI_Pin);
  pins_low(Aud_CK_GPIO_Port, Aud_CK_Pin | Aud_LRCLK_Pin | Aud_SD_Pin);

  HAL_GPIO_WritePin(Aud_PDN_GPIO_Port, Aud_PDN_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_RESET);

  set_input_pulls(GPIO_NOPULL);
}

static void set_active(void)
{
  set_input_pulls(GPIO_PULLUP);

  HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);

  pins_af(LCD_SCK_GPIO_Port, LCD_SCK_Pin | LCD_MOSI_Pin, GPIO_AF5_SPI1, GPIO_SPEED_FREQ_MEDIUM);
  pins_af(SD_SCK_GPIO_Port, SD_SCK_Pin | SD_MOSI_Pin, GPIO_AF6_SPI3, GPIO_SPEED_FREQ_MEDIUM);
  pins_af(Aud_CK_GPIO_Port, Aud_CK_Pin | Aud_LRCLK_Pin | Aud_SD_Pin, GPIO_AF5_SPI2, GPIO_SPEED_FREQ_MEDIUM);

  HAL_I2C_DeInit(&hi2c3);
  HAL_I2C_Init(&hi2c3);

  __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, 0u);
  pins_af(LCD_PWM_GPIO_Port, LCD_PWM_Pin, GPIO_AF2_TIM4, GPIO_SPEED_FREQ_LOW);
  HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1);
}

static bool read_sense(void)
{
  return HAL_GPIO_ReadPin(PWR_Sense_GPIO_Port, PWR_Sense_Pin) == GPIO_PIN_SET;
}

void ext_power_init(void)
{
  s_on = false;
  set_idle();
  s_level = read_sense();
  s_level_since = HAL_GetTick();
}

void ext_power_on_edge(void)
{
  /* Nothing to do here: ext_power_poll() samples the pin. The interrupt only wakes the loop. */
}

bool ext_power_is_on(void)
{
  return s_on;
}

bool ext_power_sense_high(void)
{
  return read_sense();
}

bool ext_power_force_off(void)
{
  if (!s_on || s_force_inhibit)
  {
    return false;
  }
  s_on = false;
  set_idle();
  s_forced = true;
  s_forced_since = HAL_GetTick();
  return true;
}

ext_event_t ext_power_poll(void)
{
  const uint32_t now = HAL_GetTick();
  const bool level = read_sense();

  if (level != s_level)
  {
    s_level = level;
    s_level_since = now;
  }
  const uint32_t stable_ms = now - s_level_since;

  if (!s_level)
  {
    s_force_inhibit = false;
  }
  if (s_forced)
  {
    if (!s_level && stable_ms >= EXT_OFF_DEBOUNCE_MS)
    {
      s_forced = false;                   /* the rail collapsed: normal start-up from here */
      printf("[pwr] extension 3V3 dropped with all signals idle\r\n");
    }
    else if (now - s_forced_since >= EXT_FORCED_MAX_MS)
    {
      s_forced = false;                   /* the 3V3 is really there: start up again */
      s_force_inhibit = true;
      printf("[pwr] extension 3V3 still present after %u ms idle: starting up again\r\n",
             (unsigned)EXT_FORCED_MAX_MS);
    }
    else
    {
      return EXT_EVT_NONE;
    }
  }

  if (!s_on && s_level && stable_ms >= EXT_ON_DEBOUNCE_MS)
  {
    s_on = true;
    set_active();
    return EXT_EVT_ON;
  }
  if (s_on && !s_level && stable_ms >= EXT_OFF_DEBOUNCE_MS)
  {
    s_on = false;
    set_idle();
    return EXT_EVT_OFF;
  }
  return EXT_EVT_NONE;
}
