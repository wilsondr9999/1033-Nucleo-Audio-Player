/**
 * @file    media.c
 * @brief   SD card handling: card detect (PC7, high = inserted), FatFs mount (exFAT, FAT32,
 *          FAT16), and a scan of the root folder for .wav and .mp3 files.
 */
#include "media.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "app_fatfs.h"
#include "ff.h"
#include "sd_spi.h"
#include "ff_gen_drv.h"

/* ST's generated diskio.c calls the driver's disk_initialize only once per run
   (disk.is_initialized latch), so a card re-inserted or re-powered was never
   initialized again and every read failed (FatFs error 1; bring-up 2026-12-28).
   unmount() clears the latch so each mount initializes the card. */
extern Disk_drvTypeDef disk;

#define CARD_DEBOUNCE_MS 200u   /* card must be in (or out) this long */

static media_state_t s_state;
static bool          s_changed;
static bool          s_powered;
static bool          s_card_level;
static uint32_t      s_card_since;
static bool          s_card_handled;
static uint32_t      s_tracks;
static char          s_first[_MAX_LFN + 1];

static void set_state(media_state_t st)
{
  if (st != s_state)
  {
    s_state = st;
    s_changed = true;
  }
}

static bool is_audio(const char *name)
{
  const char *dot = strrchr(name, '.');
  if (dot == NULL)
  {
    return false;
  }
  char ext[5] = { 0 };
  for (size_t i = 0; i < 4u && dot[1u + i] != '\0'; i++)
  {
    ext[i] = (char)tolower((unsigned char)dot[1u + i]);
  }
  return strcmp(ext, "wav") == 0 || strcmp(ext, "mp3") == 0;
}

static void unmount(void)
{
  f_mount(NULL, USERPath, 0);
  sd_deinit();
  const unsigned drv = (unsigned)(USERPath[0] - '0');
  if (drv < _VOLUMES)
  {
    disk.is_initialized[drv] = 0;
  }
  s_tracks = 0;
  s_first[0] = '\0';
}

static void mount_and_scan(void)
{
  static DIR     dir;
  static FILINFO fi;

  unmount();
  FRESULT fr = f_mount(&USERFatFs, USERPath, 1);   /* 1: mount now (runs sd_init) */
  if (fr != FR_OK)
  {
    printf("[sd] mount failed: FatFs error %d\r\n", (int)fr);
    set_state(MEDIA_ERROR);
    return;
  }

  const uint32_t mb = sd_sector_count() / 2048u;
  const char *fs = (USERFatFs.fs_type == FS_EXFAT) ? "exFAT" :
                   (USERFatFs.fs_type == FS_FAT32) ? "FAT32" :
                   (USERFatFs.fs_type == FS_FAT16) ? "FAT16" : "FAT12";
  printf("[sd] %s card, %lu MB, %s\r\n", sd_type_name(sd_type()), (unsigned long)mb, fs);

  fr = f_opendir(&dir, USERPath);
  while (fr == FR_OK)
  {
    fr = f_readdir(&dir, &fi);
    if (fr != FR_OK || fi.fname[0] == '\0')
    {
      break;
    }
    if ((fi.fattrib & (AM_DIR | AM_HID | AM_SYS)) != 0u || !is_audio(fi.fname))
    {
      continue;
    }
    if (s_tracks == 0u)
    {
      strncpy(s_first, fi.fname, sizeof s_first - 1u);
    }
    s_tracks++;
    printf("[sd]   %s (%lu bytes)\r\n", fi.fname, (unsigned long)fi.fsize);
  }
  f_closedir(&dir);
  if (fr != FR_OK)
  {
    printf("[sd] directory read failed: FatFs error %d\r\n", (int)fr);
    set_state(MEDIA_ERROR);
    return;
  }
  printf("[sd] %lu audio file(s) in the root folder\r\n", (unsigned long)s_tracks);
  set_state(MEDIA_READY);
}

void media_power_on(void)
{
  s_powered = true;
  s_card_level = sd_card_present();
  s_card_since = HAL_GetTick() - CARD_DEBOUNCE_MS;   /* act on the current level at once */
  s_card_handled = false;
}

void media_power_off(void)
{
  s_powered = false;
  unmount();
  set_state(MEDIA_OFF);
}

void media_on_card_detect(void)
{
  /* media_poll() samples the pin; the interrupt only wakes the loop */
}

void media_poll(void)
{
  if (!s_powered)
  {
    return;
  }
  const uint32_t now = HAL_GetTick();
  const bool level = sd_card_present();
  if (level != s_card_level)
  {
    s_card_level = level;
    s_card_since = now;
    s_card_handled = false;
  }
  if (s_card_handled || now - s_card_since < CARD_DEBOUNCE_MS)
  {
    return;
  }
  s_card_handled = true;

  if (s_card_level)
  {
    printf("[sd] card inserted\r\n");
    mount_and_scan();
  }
  else
  {
    printf("[sd] no card\r\n");
    unmount();
    set_state(MEDIA_NO_CARD);
  }
}

bool media_track_path(uint32_t index, char *path, uint32_t size)
{
  static DIR     dir;
  static FILINFO fi;
  uint32_t n = 0;
  bool found = false;

  if (s_state != MEDIA_READY || f_opendir(&dir, USERPath) != FR_OK)
  {
    return false;
  }
  while (!found && f_readdir(&dir, &fi) == FR_OK && fi.fname[0] != '\0')
  {
    if ((fi.fattrib & (AM_DIR | AM_HID | AM_SYS)) == 0u && is_audio(fi.fname))
    {
      if (n == index)
      {
        snprintf(path, size, "%s%s", USERPath, fi.fname);
        found = true;
      }
      n++;
    }
  }
  f_closedir(&dir);
  return found;
}

media_state_t media_state(void)
{
  return s_state;
}

bool media_changed(void)
{
  const bool c = s_changed;
  s_changed = false;
  return c;
}

uint32_t media_track_count(void)
{
  return s_tracks;
}

const char *media_first_track(void)
{
  return s_first;
}
