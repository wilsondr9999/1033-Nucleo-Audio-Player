/**
 * @file    st7735.c
 * @brief   ER-TFT0.96-4 / ST7735S driver, blocking SPI1 transfers.
 *
 * Every transfer first checks EXT_3V3_SENSE: if the extension board has lost its 3V3, the
 * driver stops at once and reports not ready, so nothing is driven into the unpowered
 * display (1033 Pin Plan power-up rule).
 */
#include "st7735.h"
#include <string.h>
#include "main.h"
#include "ext_power.h"
#include "font6x12.h"

extern SPI_HandleTypeDef hspi1;
extern TIM_HandleTypeDef htim4;

#define SPI_TIMEOUT_MS 50u

/* ST7735S commands */
#define CMD_SLPOUT  0x11u
#define CMD_INVON   0x21u
#define CMD_DISPON  0x29u
#define CMD_CASET   0x2Au
#define CMD_RASET   0x2Bu
#define CMD_RAMWR   0x2Cu
#define CMD_MADCTL  0x36u
#define CMD_COLMOD  0x3Au

/* Landscape: MV=1 (rows/columns swapped), BGR=1. 0x68 is East Rising's horizontal mode;
   0xA8 is the same turned by 180 degrees (MX and MY flipped). */
#if LCD_ROTATE_180
#define MADCTL_LANDSCAPE 0xA8u
#else
#define MADCTL_LANDSCAPE 0x68u
#endif

/* The 80 x 160 panel sits in the ST7735S's 132 x 162 RAM at column 26, row 1; in landscape
   the window is x + 1, y + 26 (East Rising LCD_SetPos_Horizontal). The offsets are the
   same either way round, because the panel is centred in the RAM. */
#define X_OFFSET 1u
#define Y_OFFSET 26u

static bool s_ready;

/* Big enough for one 6 x 12 glyph at scale 3 (18 x 36), or two display lines of 160 pixels */
#define PIXBUF_PIXELS (18u * 36u)
static uint8_t s_pixbuf[PIXBUF_PIXELS * 2u];

static bool powered(void)
{
  if (!ext_power_sense_high())
  {
    s_ready = false;
  }
  return ext_power_sense_high();
}

static inline void cs(bool active)
{
  HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, active ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static inline void dc_data(bool data)
{
  HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static bool spi_tx(const uint8_t *buf, uint16_t len)
{
  return HAL_SPI_Transmit(&hspi1, (uint8_t *)buf, len, SPI_TIMEOUT_MS) == HAL_OK;
}

/* One command with optional parameters, in one CS-low transaction. */
static bool cmd(uint8_t c, const uint8_t *params, uint16_t n)
{
  if (!powered())
  {
    return false;
  }
  bool ok;
  cs(true);
  dc_data(false);
  ok = spi_tx(&c, 1);
  if (ok && n > 0u)
  {
    dc_data(true);
    ok = spi_tx(params, n);
  }
  cs(false);
  return ok;
}

static bool window(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
  const uint16_t x0 = (uint16_t)(x + X_OFFSET), x1 = (uint16_t)(x + w - 1u + X_OFFSET);
  const uint16_t y0 = (uint16_t)(y + Y_OFFSET), y1 = (uint16_t)(y + h - 1u + Y_OFFSET);
  const uint8_t ca[4] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
  const uint8_t ra[4] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
  return cmd(CMD_CASET, ca, 4) && cmd(CMD_RASET, ra, 4);
}

/* Write w x h pixels: RAMWR, then the pixel bytes (big-endian RGB565). 'repeat' sends the
   same buffer several times (for fills). */
static bool write_pixels(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                         const uint8_t *buf, uint16_t len, uint32_t repeat)
{
  if (!window(x, y, w, h) || !powered())
  {
    return false;
  }
  const uint8_t c = CMD_RAMWR;
  bool ok;
  cs(true);
  dc_data(false);
  ok = spi_tx(&c, 1);
  dc_data(true);
  for (uint32_t i = 0; ok && i < repeat; i++)
  {
    ok = powered() && spi_tx(buf, len);
  }
  cs(false);
  return ok;
}

static bool delay_powered(uint32_t ms)
{
  const uint32_t t0 = HAL_GetTick();
  while (HAL_GetTick() - t0 < ms)
  {
    if (!powered())
    {
      return false;
    }
  }
  return true;
}

bool lcd_init(void)
{
  /* East Rising ST7735_Initial: reset 50 ms low, 150 ms wait, SLPOUT, 120 ms */
  static const uint8_t frmctr[3]  = { 0x05, 0x3A, 0x3A };
  static const uint8_t frmctr3[6] = { 0x05, 0x3A, 0x3A, 0x05, 0x3A, 0x3A };
  static const uint8_t invctr[1]  = { 0x03 };
  static const uint8_t pwctr1[3]  = { 0x62, 0x02, 0x04 };
  static const uint8_t pwctr2[1]  = { 0xC0 };
  static const uint8_t pwctr3[2]  = { 0x0D, 0x00 };
  static const uint8_t pwctr4[2]  = { 0x8D, 0x6A };
  static const uint8_t pwctr5[2]  = { 0x8D, 0xEE };
  static const uint8_t vmctr1[1]  = { 0x0E };
  static const uint8_t gmctrp[16] = { 0x10, 0x0E, 0x02, 0x03, 0x0E, 0x07, 0x02, 0x07,
                                      0x0A, 0x12, 0x27, 0x37, 0x00, 0x0D, 0x0E, 0x10 };
  static const uint8_t gmctrn[16] = { 0x10, 0x0E, 0x03, 0x03, 0x0F, 0x06, 0x02, 0x08,
                                      0x0A, 0x13, 0x26, 0x36, 0x00, 0x0D, 0x0E, 0x10 };
  static const uint8_t colmod[1]  = { 0x05 };           /* 16 bits per pixel */
  static const uint8_t madctl[1]  = { MADCTL_LANDSCAPE };

  s_ready = false;
  cs(false);
  HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
  if (!delay_powered(50))
  {
    return false;
  }
  HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
  if (!delay_powered(150) || !cmd(CMD_SLPOUT, NULL, 0) || !delay_powered(120))
  {
    return false;
  }

  bool ok = cmd(CMD_INVON, NULL, 0) &&
            cmd(0xB1, frmctr, sizeof frmctr) &&
            cmd(0xB2, frmctr, sizeof frmctr) &&
            cmd(0xB3, frmctr3, sizeof frmctr3) &&
            cmd(0xB4, invctr, sizeof invctr) &&
            cmd(0xC0, pwctr1, sizeof pwctr1) &&
            cmd(0xC1, pwctr2, sizeof pwctr2) &&
            cmd(0xC2, pwctr3, sizeof pwctr3) &&
            cmd(0xC3, pwctr4, sizeof pwctr4) &&
            cmd(0xC4, pwctr5, sizeof pwctr5) &&
            cmd(0xC5, vmctr1, sizeof vmctr1) &&
            cmd(0xE0, gmctrp, sizeof gmctrp) &&
            cmd(0xE1, gmctrn, sizeof gmctrn) &&
            cmd(CMD_COLMOD, colmod, sizeof colmod) &&
            cmd(CMD_MADCTL, madctl, sizeof madctl);
  if (!ok)
  {
    return false;
  }

  s_ready = true;
  lcd_fill(LCD_BLACK);                 /* clear the RAM before the display is switched on */
  if (!s_ready || !cmd(CMD_DISPON, NULL, 0))
  {
    s_ready = false;
    return false;
  }
  return true;
}

void lcd_off(void)
{
  s_ready = false;
}

bool lcd_ready(void)
{
  return s_ready && ext_power_sense_high();
}

void lcd_backlight(uint8_t percent)
{
  if (percent > LCD_BL_MAX_PCT)
  {
    percent = LCD_BL_MAX_PCT;
  }
  const uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim4) + 1u;
  __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, (period * percent) / 100u);
}

void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, lcd_color_t c)
{
  if (!lcd_ready() || x >= LCD_W || y >= LCD_H || w == 0u || h == 0u)
  {
    return;
  }
  if (x + w > LCD_W)
  {
    w = (uint16_t)(LCD_W - x);
  }
  if (y + h > LCD_H)
  {
    h = (uint16_t)(LCD_H - y);
  }

  /* Fill the buffer with as many whole rows as fit, then send it repeatedly. */
  uint32_t rows_per_buf = PIXBUF_PIXELS / w;
  if (rows_per_buf > h)
  {
    rows_per_buf = h;
  }
  const uint32_t px = rows_per_buf * w;
  for (uint32_t i = 0; i < px; i++)
  {
    s_pixbuf[2u * i] = (uint8_t)(c >> 8);
    s_pixbuf[2u * i + 1u] = (uint8_t)c;
  }
  const uint32_t full = h / rows_per_buf;
  const uint32_t rest = h % rows_per_buf;

  if (!write_pixels(x, y, w, (uint16_t)(full * rows_per_buf), s_pixbuf, (uint16_t)(px * 2u), full))
  {
    return;
  }
  if (rest != 0u)
  {
    write_pixels(x, (uint16_t)(y + full * rows_per_buf), w, (uint16_t)rest, s_pixbuf,
                 (uint16_t)(rest * w * 2u), 1);
  }
}

void lcd_fill(lcd_color_t c)
{
  lcd_fill_rect(0, 0, LCD_W, LCD_H, c);
}

uint16_t lcd_char(uint16_t x, uint16_t y, char ch, lcd_color_t fg, lcd_color_t bg, uint8_t scale)
{
  if (scale < 1u)
  {
    scale = 1u;
  }
  if (scale > 3u)
  {
    scale = 3u;
  }
  const uint16_t w = (uint16_t)(FONT6X12_W * scale), h = (uint16_t)(FONT6X12_H * scale);
  if (!lcd_ready() || x + w > LCD_W || y + h > LCD_H)
  {
    return x;
  }
  uint8_t idx = (uint8_t)ch;
  if (idx < FONT6X12_FIRST || idx >= FONT6X12_FIRST + FONT6X12_COUNT)
  {
    idx = (uint8_t)'?';
  }
  const uint8_t *glyph = font6x12[idx - FONT6X12_FIRST];

  uint32_t i = 0;
  for (uint16_t row = 0; row < h; row++)
  {
    const uint8_t bits = glyph[row / scale];
    for (uint16_t col = 0; col < w; col++)
    {
      const lcd_color_t c = (bits & (0x80u >> (col / scale))) ? fg : bg;
      s_pixbuf[i++] = (uint8_t)(c >> 8);
      s_pixbuf[i++] = (uint8_t)c;
    }
  }
  write_pixels(x, y, w, h, s_pixbuf, (uint16_t)i, 1);
  return (uint16_t)(x + w);
}

uint16_t lcd_text(uint16_t x, uint16_t y, const char *s, lcd_color_t fg, lcd_color_t bg, uint8_t scale)
{
  while (*s != '\0' && x + FONT6X12_W * scale <= LCD_W)
  {
    x = lcd_char(x, y, *s++, fg, bg, scale);
  }
  return x;
}

uint16_t lcd_text_width(const char *s, uint8_t scale)
{
  return (uint16_t)(strlen(s) * FONT6X12_W * scale);
}

void lcd_text_centered(uint16_t y, const char *s, lcd_color_t fg, lcd_color_t bg, uint8_t scale)
{
  const uint16_t w = lcd_text_width(s, scale);
  lcd_text(w < LCD_W ? (uint16_t)((LCD_W - w) / 2u) : 0u, y, s, fg, bg, scale);
}
