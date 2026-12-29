/**
 * @file    settings.c
 * @brief   Volume and brightness in flash.
 *
 * The STM32G474 runs in dual-bank mode (DBANK = 1, 2 KB pages; checked 2026-12-28), so the
 * last page of bank 2 (0x0807F800) can be erased and written while the code runs from bank 1
 * without stalling it. The linker script keeps that page out of the program (FLASH 510K).
 *
 * The page holds 8-byte records, appended one after another; the last valid one wins. When
 * the page is full it is erased and the next record goes at its start (256 saves per erase,
 * 10 k erase cycles: millions of saves). A record is saved SETTINGS_SAVE_DELAY_MS after the
 * last change, and only if it differs from the stored one.
 */
#include "settings.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "main.h"

#define SETTINGS_PAGE_ADDR      0x0807F800u
#define SETTINGS_PAGE_SIZE      2048u
#define SETTINGS_BANK           FLASH_BANK_2
#define SETTINGS_PAGE_IN_BANK   127u
#define SETTINGS_MAGIC          0x1033u
#define SETTINGS_SAVE_DELAY_MS  3000u

#define DEFAULT_VOL_HALF_DB     (-40)   /* -20 dB, as before stage 6 */
#define DEFAULT_BRIGHT_LEVEL    8u      /* 50 % duty, as before stage 6 */

typedef struct
{
  uint16_t magic;
  int16_t  vol_half_db;
  uint8_t  bright_level;
  uint8_t  spare;
  uint16_t check;        /* ~(sum of the first three 16-bit words) */
} record_t;

_Static_assert(sizeof(record_t) == 8u, "one flash double-word per record");

static settings_t s_cur;
static settings_t s_saved;
static uint32_t   s_next_addr;     /* first erased slot, or the page end */
static bool       s_dirty;
static uint32_t   s_change_tick;

static uint16_t check_of(const record_t *r)
{
  const uint16_t *w = (const uint16_t *)r;
  return (uint16_t)~(uint16_t)(w[0] + w[1] + w[2]);
}

static bool record_valid(const record_t *r)
{
  return r->magic == SETTINGS_MAGIC && r->check == check_of(r);
}

void settings_init(void)
{
  s_cur = (settings_t){ DEFAULT_VOL_HALF_DB, DEFAULT_BRIGHT_LEVEL };
  s_next_addr = SETTINGS_PAGE_ADDR + SETTINGS_PAGE_SIZE;
  bool found = false;
  for (uint32_t a = SETTINGS_PAGE_ADDR; a < SETTINGS_PAGE_ADDR + SETTINGS_PAGE_SIZE; a += 8u)
  {
    const record_t *r = (const record_t *)a;
    const uint32_t *raw = (const uint32_t *)a;
    if (raw[0] == 0xFFFFFFFFu && raw[1] == 0xFFFFFFFFu)
    {
      s_next_addr = a;
      break;
    }
    if (record_valid(r))
    {
      s_cur.vol_half_db = r->vol_half_db;
      s_cur.bright_level = r->bright_level;
      found = true;
    }
  }
  s_saved = s_cur;
  s_dirty = false;
  printf("[cfg] %s: volume %d.%d dB, brightness %u\r\n", found ? "settings restored" : "no saved settings, defaults",
         s_cur.vol_half_db / 2, (s_cur.vol_half_db % 2) ? 5 : 0, s_cur.bright_level);
}

const settings_t *settings_get(void)
{
  return &s_cur;
}

void settings_set(const settings_t *s)
{
  s_cur = *s;
  s_dirty = true;
  s_change_tick = HAL_GetTick();
}

static bool save_now(void)
{
  record_t r = { SETTINGS_MAGIC, s_cur.vol_half_db, s_cur.bright_level, 0xFFu, 0 };
  r.check = check_of(&r);
  uint64_t dw;
  memcpy(&dw, &r, sizeof dw);

  HAL_StatusTypeDef st = HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
  if (st == HAL_OK && s_next_addr >= SETTINGS_PAGE_ADDR + SETTINGS_PAGE_SIZE)
  {
    FLASH_EraseInitTypeDef er = { .TypeErase = FLASH_TYPEERASE_PAGES, .Banks = SETTINGS_BANK,
                                  .Page = SETTINGS_PAGE_IN_BANK, .NbPages = 1u };
    uint32_t bad = 0;
    st = HAL_FLASHEx_Erase(&er, &bad);
    s_next_addr = SETTINGS_PAGE_ADDR;
  }
  if (st == HAL_OK)
  {
    st = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, s_next_addr, dw);
  }
  HAL_FLASH_Lock();
  if (st != HAL_OK || !record_valid((const record_t *)s_next_addr))
  {
    printf("[cfg] save failed (HAL %d, flash error 0x%08lX)\r\n", (int)st, (unsigned long)HAL_FLASH_GetError());
    s_next_addr = SETTINGS_PAGE_ADDR + SETTINGS_PAGE_SIZE;   /* erase before the next try */
    return false;
  }
  printf("[cfg] saved at 0x%08lX: volume %d.%d dB, brightness %u\r\n", (unsigned long)s_next_addr,
         s_cur.vol_half_db / 2, (s_cur.vol_half_db % 2) ? 5 : 0, s_cur.bright_level);
  s_next_addr += 8u;
  return true;
}

void settings_poll(void)
{
  if (!s_dirty || HAL_GetTick() - s_change_tick < SETTINGS_SAVE_DELAY_MS)
  {
    return;
  }
  s_dirty = false;
  if (s_cur.vol_half_db == s_saved.vol_half_db && s_cur.bright_level == s_saved.bright_level)
  {
    return;
  }
  if (save_now())
  {
    s_saved = s_cur;
  }
}
