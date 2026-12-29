/**
 * @file    ui.c
 * @brief   Screens on the 160 x 80 display (6 x 12 font: 26 characters x 6 lines at scale 1).
 */
#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "st7735.h"

#define CHARS_PER_LINE (LCD_W / 6u)   /* 26 */
#define BAR_Y   52u
#define BAR_H   8u
#define TIME_Y  66u

static void fmt_time(char *buf, size_t n, uint32_t s)
{
  snprintf(buf, n, "%lu:%02lu", (unsigned long)(s / 60u), (unsigned long)(s % 60u));
}

static uint8_t s_backlight_pct = UI_BACKLIGHT_DEFAULT_PCT;
static uint8_t s_amp_level;

/* Temperature band between the elapsed and remaining times (the time line is redrawn each second). */
static void draw_amp_temp(void)
{
  static const char *const txt[5] = { "<112C", ">112C", ">122C", ">134C", ">146C" };
  const lcd_color_t col[5] = { LCD_GREY, LCD_YELLOW, LCD_RGB(255, 140, 0), LCD_RED, LCD_RED };
  const uint8_t l = (s_amp_level > 4u) ? 4u : s_amp_level;
  const uint16_t w = lcd_text_width(txt[l], 1);
  lcd_text((uint16_t)((LCD_W - w) / 2u), TIME_Y, txt[l], col[l], LCD_BLACK, 1);
}

void ui_set_backlight(uint8_t percent)
{
  s_backlight_pct = percent;
  if (lcd_ready())
  {
    lcd_backlight(percent);
  }
}

void ui_header(const char *text, lcd_color_t colour)
{
  if (!lcd_ready())
  {
    return;
  }
  const uint16_t paused_w = lcd_text_width("PAUSED", 1);
  lcd_fill_rect(0, 2, (uint16_t)(LCD_W - paused_w - 2u), 12, LCD_BLACK);
  lcd_text(0, 2, text, colour, LCD_BLACK, 1);
}

void ui_power_up(void)
{
  if (!lcd_init())
  {
    return;
  }
  lcd_text_centered(14, "1033 Audio", LCD_WHITE, LCD_BLACK, 2);
  lcd_text_centered(48, "Checking USB-C supply", LCD_GREY, LCD_BLACK, 1);
  lcd_backlight(s_backlight_pct);
}

void ui_show_supply(usbpd_result_t r, const usbpd_contract_t *c)
{
  char line[CHARS_PER_LINE + 1u];

  if (!lcd_ready())
  {
    return;
  }
  lcd_fill(LCD_BLACK);
  switch (r)
  {
    case USBPD_RESULT_OK_20V:
      lcd_text_centered(14, "Power OK", LCD_GREEN, LCD_BLACK, 2);
      lcd_text_centered(48, "USB-C PD 20 V 2.5 A", LCD_WHITE, LCD_BLACK, 1);
      break;

    case USBPD_RESULT_INCOMPATIBLE:
      lcd_text_centered(2, "INCOMPATIBLE", LCD_RED, LCD_BLACK, 2);
      lcd_text_centered(28, "USB-C SUPPLY", LCD_RED, LCD_BLACK, 1);
      lcd_text_centered(44, "Needs 20 V 2.5 A (50 W)", LCD_WHITE, LCD_BLACK, 1);
      if (c->object_pos <= 1u)
      {
        /* position 0: USB-C only (no PD); position 1: the source's 5 V PDO */
        snprintf(line, sizeof line, "Got 5 V%s", c->object_pos == 0u ? " (no PD)" : "");
      }
      else
      {
        snprintf(line, sizeof line, "Got PDO %u, %u.%02u A", c->object_pos,
                 c->op_current_ma / 1000u, (c->op_current_ma % 1000u) / 10u);
      }
      lcd_text_centered(60, line, LCD_YELLOW, LCD_BLACK, 1);
      break;

    case USBPD_RESULT_ERROR:
      lcd_text_centered(14, "PD ERROR", LCD_RED, LCD_BLACK, 2);
      lcd_text_centered(48, "STUSB4500 not responding", LCD_WHITE, LCD_BLACK, 1);
      break;

    default:
      lcd_text_centered(48, "Checking USB-C supply", LCD_GREY, LCD_BLACK, 1);
      break;
  }
}

void ui_sd_status(media_state_t st, uint32_t tracks)
{
  char line[CHARS_PER_LINE + 1u];
  lcd_color_t colour = LCD_YELLOW;

  if (!lcd_ready())
  {
    return;
  }
  switch (st)
  {
    case MEDIA_NO_CARD:
      snprintf(line, sizeof line, "Insert SD card");
      break;
    case MEDIA_ERROR:
      snprintf(line, sizeof line, "SD card error");
      colour = LCD_RED;
      break;
    case MEDIA_READY:
      snprintf(line, sizeof line, "SD: %lu audio file%s", (unsigned long)tracks, tracks == 1u ? "" : "s");
      colour = (tracks > 0u) ? LCD_GREEN : LCD_YELLOW;
      break;
    default:
      line[0] = '\0';
      break;
  }
  lcd_fill_rect(0, 64, LCD_W, 12, LCD_BLACK);
  lcd_text_centered(64, line, colour, LCD_BLACK, 1);
}

void ui_progress(uint32_t elapsed_s, uint32_t total_s)
{
  char t[12];
  char r[13];

  if (!lcd_ready())
  {
    return;
  }
  if (elapsed_s > total_s)
  {
    elapsed_s = total_s;
  }
  const uint16_t fill = (total_s != 0u) ? (uint16_t)((LCD_W - 2u) * elapsed_s / total_s) : 0u;
  lcd_fill_rect(0, BAR_Y, LCD_W, 1, LCD_GREY);
  lcd_fill_rect(0, (uint16_t)(BAR_Y + BAR_H - 1u), LCD_W, 1, LCD_GREY);
  lcd_fill_rect(0, BAR_Y, 1, BAR_H, LCD_GREY);
  lcd_fill_rect(LCD_W - 1u, BAR_Y, 1, BAR_H, LCD_GREY);
  lcd_fill_rect(1, BAR_Y + 1u, fill, BAR_H - 2u, LCD_CYAN);
  lcd_fill_rect((uint16_t)(1u + fill), BAR_Y + 1u, (uint16_t)(LCD_W - 2u - fill), BAR_H - 2u, LCD_DKGREY);

  fmt_time(t, sizeof t, elapsed_s);
  r[0] = '-';
  fmt_time(r + 1, sizeof r - 1u, total_s - elapsed_s);
  lcd_fill_rect(0, TIME_Y, LCD_W, 12, LCD_BLACK);
  lcd_text(0, TIME_Y, t, LCD_WHITE, LCD_BLACK, 1);
  lcd_text((uint16_t)(LCD_W - lcd_text_width(r, 1)), TIME_Y, r, LCD_WHITE, LCD_BLACK, 1);
  draw_amp_temp();
}

void ui_amp_temp(uint8_t level)
{
  s_amp_level = level;
  if (lcd_ready())
  {
    draw_amp_temp();
  }
}

void ui_paused(bool paused)
{
  if (!lcd_ready())
  {
    return;
  }
  const char *txt = "PAUSED";
  const uint16_t w = lcd_text_width(txt, 1);
  if (paused)
  {
    lcd_text((uint16_t)(LCD_W - w), 2, txt, LCD_YELLOW, LCD_BLACK, 1);
  }
  else
  {
    lcd_fill_rect((uint16_t)(LCD_W - w), 2, w, 12, LCD_BLACK);
  }
}

void ui_message(const char *title, const char *line, bool error)
{
  if (!lcd_ready())
  {
    return;
  }
  lcd_fill(LCD_BLACK);
  lcd_text_centered(20, title, error ? LCD_RED : LCD_YELLOW, LCD_BLACK, 1);
  lcd_text_centered(44, line, LCD_WHITE, LCD_BLACK, 1);
}

void ui_now_playing(const char *title, uint32_t elapsed_s, uint32_t total_s)
{
  char line[CHARS_PER_LINE + 1u];

  if (!lcd_ready())
  {
    return;
  }
  lcd_fill(LCD_BLACK);
  lcd_text(0, 2, "Now playing", LCD_GREY, LCD_BLACK, 1);

  /* Title on up to two lines; a longer one ends in "..." (scrolling can come later) */
  size_t len = strlen(title);
  for (uint16_t ln = 0; ln < 2u && len > 0u; ln++)
  {
    size_t n = len > CHARS_PER_LINE ? CHARS_PER_LINE : len;
    memcpy(line, title, n);
    line[n] = '\0';
    if (ln == 1u && len > CHARS_PER_LINE)
    {
      memcpy(&line[CHARS_PER_LINE - 3u], "...", 4);
    }
    lcd_text(0, (uint16_t)(18u + 14u * ln), line, LCD_WHITE, LCD_BLACK, 1);
    title += n;
    len -= n;
  }
  ui_progress(elapsed_s, total_s);
}
