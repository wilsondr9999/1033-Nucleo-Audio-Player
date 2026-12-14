/**
 * @file    ext_power.c
 * @brief   Extension-board 3V3 sense and idle/active pin states.
 *
 * Idle (extension 3V3 absent):
 *  - GPIO outputs LCD_CS, LCD_DC, LCD_RST, SD_CS, Aud_PDN driven low.
 *  - LCD_PWM (PB6) as a GPIO output, low; TIM4 stopped.
 *  - Internal pull-ups off on the inputs that have an external pull-up to the
 *    extension 3V3 (BTN_Play, BTN_Next, PD_Alert, Aud_FAULT, SD_CardDet, ENC_SW), so the
 *    Nucleo's 3V3 cannot feed the unpowered board through them.
 *  - SPI1/SPI3/I2S2 are not enabled (no transfers), I2C3 is open-drain.
 *
 * Active (extension 3V3 present):
 *  - LCD_CS and SD_CS high (deselected). LCD_RST stays low and Aud_PDN stays low until
 *    their drivers release them.
 *  - Pull-ups back on, as configured in CubeMX.
 *  - I2C3 re-initialised (clears any bus state left from a power loss).
 *  - LCD_PWM back on TIM4_CH1 at 0 % duty: with the inverted polarity the pin sits high,
 *    so the backlight P-FET Q2 is off.
 */
#include "ext_power.h"
#include "main.h"

#define EXT_ON_DEBOUNCE_MS  50u  /* 3V3 must be stable high this long */
#define EXT_OFF_DEBOUNCE_MS 1u   /* and low this long to count as gone */

extern I2C_HandleTypeDef hi2c3;
extern TIM_HandleTypeDef htim4;

static bool     s_on;
static bool     s_level;
static uint32_t s_level_since;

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

static void lcd_pwm_pin(bool timer)
{
  GPIO_InitTypeDef g = { 0 };
  g.Pin = LCD_PWM_Pin;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  if (timer)
  {
    g.Mode = GPIO_MODE_AF_PP;
    g.Alternate = GPIO_AF2_TIM4;
  }
  else
  {
    HAL_GPIO_WritePin(LCD_PWM_GPIO_Port, LCD_PWM_Pin, GPIO_PIN_RESET);
    g.Mode = GPIO_MODE_OUTPUT_PP;
  }
  HAL_GPIO_Init(LCD_PWM_GPIO_Port, &g);
}

static void set_idle(void)
{
  HAL_TIM_PWM_Stop(&htim4, TIM_CHANNEL_1);
  lcd_pwm_pin(false);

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

  HAL_I2C_DeInit(&hi2c3);
  HAL_I2C_Init(&hi2c3);

  __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, 0u);
  lcd_pwm_pin(true);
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
