/**
 * @file    st7735.h
 * @brief   Driver for the East Rising ER-TFT0.96-4 (0.96" IPS, 80 x 160, ST7735S) on SPI1,
 *          used in landscape: 160 x 80 pixels, origin at the top left.
 *
 * Pins: LCD_SCK PA5, LCD_MOSI PA7 (SPI1, mode 0, 10.6 MHz; ST7735S write cycle min 66 ns),
 * LCD_CS PA4, LCD_DC PA6, LCD_RST PB0, backlight LCD_PWM PB6 (TIM4_CH1, inverted, P-FET Q2).
 * Init sequence and RAM offsets from East Rising's example code (7735.h, ST7735_Initial and
 * LCD_SetPos_Horizontal).
 */
#ifndef ST7735_H
#define ST7735_H

#include <stdbool.h>
#include <stdint.h>

#define LCD_W 160u
#define LCD_H 80u

/* Set to 1 if the picture is upside down as mounted (rotates by 180 degrees). */
#ifndef LCD_ROTATE_180
#define LCD_ROTATE_180 0
#endif

/* Backlight: LED current is ~15 mA typical, up to ~25 mA with a low-Vf LED (R8 15 R),
   so the duty cycle is capped to keep the average at or below 20 mA (1033 Pin Plan). */
#define LCD_BL_MAX_PCT 80u

typedef uint16_t lcd_color_t; /* RGB565 */

#define LCD_RGB(r, g, b) (lcd_color_t)((((uint16_t)(r) & 0xF8u) << 8) | (((uint16_t)(g) & 0xFCu) << 3) | ((uint16_t)(b) >> 3))

#define LCD_BLACK   LCD_RGB(0, 0, 0)
#define LCD_WHITE   LCD_RGB(255, 255, 255)
#define LCD_RED     LCD_RGB(255, 0, 0)
#define LCD_GREEN   LCD_RGB(0, 255, 0)
#define LCD_BLUE    LCD_RGB(0, 0, 255)
#define LCD_YELLOW  LCD_RGB(255, 255, 0)
#define LCD_CYAN    LCD_RGB(0, 255, 255)
#define LCD_GREY    LCD_RGB(128, 128, 128)
#define LCD_DKGREY  LCD_RGB(48, 48, 48)

bool lcd_init(void);           /* reset + init; false if the extension 3V3 went away */
void lcd_off(void);            /* mark the display as unpowered (call when the 3V3 goes) */
bool lcd_ready(void);

void lcd_backlight(uint8_t percent);  /* 0..100, limited to LCD_BL_MAX_PCT */

void lcd_fill(lcd_color_t c);
void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, lcd_color_t c);

/* Text in the 6 x 12 font, scale 1..3. Returns the x after the last character drawn.
   Characters that would run past the right edge are not drawn. */
uint16_t lcd_char(uint16_t x, uint16_t y, char ch, lcd_color_t fg, lcd_color_t bg, uint8_t scale);
uint16_t lcd_text(uint16_t x, uint16_t y, const char *s, lcd_color_t fg, lcd_color_t bg, uint8_t scale);
uint16_t lcd_text_width(const char *s, uint8_t scale);
void     lcd_text_centered(uint16_t y, const char *s, lcd_color_t fg, lcd_color_t bg, uint8_t scale);

#endif /* ST7735_H */
