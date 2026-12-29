/**
 * @file    media.c
 * @brief   SD card handling: card detect (PC7, high = inserted), FatFs mount (exFAT, FAT32,
 *          FAT16), and a scan of the root folder for .wav and .mp3 files.
 *
 * The scan keeps the names in a pool and sorts them by name, so tracks play in name order
 * whatever order they were copied to the card. The sort is the one Windows Explorer shows:
 * case-insensitive, with runs of digits compared as numbers ("2 x" before "10 x").
 */
#include "media.h"
#include <stdio.h>
#include <stdlib.h>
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

#define CARD_DEBOUNCE_MS 200u   /* card must be out this long */
/* The push-push slot signals card detect while the card is still moving (pushed past the latch,
   then springing back), so a card must be in for longer before it is read, and a failed mount
   is retried: an "SD card read error" was seen on 2026-12-28 that a re-insert cleared. */
#define CARD_SETTLE_MS   500u   /* card must be in this long before the first mount */
#define MOUNT_TRIES      3u
#define MOUNT_RETRY_MS   500u
#define MEDIA_MAX_TRACKS 512u   /* audio files listed from the root folder */
#define MEDIA_NAME_POOL  16384u /* bytes for their names (about 40 bytes each typical) */

static media_state_t s_state;
static bool          s_changed;
static bool          s_powered;
static bool          s_card_level;
static uint32_t      s_card_since;
static bool          s_card_handled;
static uint32_t      s_mount_try;    /* mount attempts for the present card */
static uint32_t      s_tracks;
static char          s_names[MEDIA_NAME_POOL];      /* names, each '\0'-terminated */
static uint16_t      s_order[MEDIA_MAX_TRACKS];     /* offsets into s_names, sorted by name */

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

/* Explorer-style name order: case-insensitive, digit runs compared by value. */
static int name_cmp(const char *a, const char *b)
{
  while (*a != '\0' && *b != '\0')
  {
    if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b))
    {
      while (*a == '0' && isdigit((unsigned char)a[1])) { a++; }
      while (*b == '0' && isdigit((unsigned char)b[1])) { b++; }
      size_t la = 0, lb = 0;
      while (isdigit((unsigned char)a[la])) { la++; }
      while (isdigit((unsigned char)b[lb])) { lb++; }
      if (la != lb)
      {
        return la < lb ? -1 : 1;                 /* fewer digits: smaller number */
      }
      const int c = strncmp(a, b, la);
      if (c != 0)
      {
        return c;
      }
      a += la;
      b += lb;
    }
    else
    {
      const int ca = tolower((unsigned char)*a);
      const int cb = tolower((unsigned char)*b);
      if (ca != cb)
      {
        return ca - cb;
      }
      a++;
      b++;
    }
  }
  return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int order_cmp(const void *x, const void *y)
{
  return name_cmp(&s_names[*(const uint16_t *)x], &s_names[*(const uint16_t *)y]);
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
}

static bool mount_and_scan(void)
{
  static DIR     dir;
  static FILINFO fi;

  unmount();
  FRESULT fr = f_mount(&USERFatFs, USERPath, 1);   /* 1: mount now (runs sd_init) */
  if (fr != FR_OK)
  {
    printf("[sd] mount failed: FatFs error %d, card init: %s\r\n", (int)fr,
           sd_status_name(sd_last_init_status()));
    return false;
  }

  const uint32_t mb = sd_sector_count() / 2048u;
  const char *fs = (USERFatFs.fs_type == FS_EXFAT) ? "exFAT" :
                   (USERFatFs.fs_type == FS_FAT32) ? "FAT32" :
                   (USERFatFs.fs_type == FS_FAT16) ? "FAT16" : "FAT12";
  printf("[sd] %s card, %lu MB, %s\r\n", sd_type_name(sd_type()), (unsigned long)mb, fs);

  uint32_t used = 0, dropped = 0;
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
    const size_t len = strlen(fi.fname) + 1u;
    if (s_tracks >= MEDIA_MAX_TRACKS || used + len > MEDIA_NAME_POOL)
    {
      dropped++;
      continue;
    }
    memcpy(&s_names[used], fi.fname, len);
    s_order[s_tracks++] = (uint16_t)used;
    used += (uint32_t)len;
  }
  f_closedir(&dir);
  if (fr != FR_OK)
  {
    printf("[sd] directory read failed: FatFs error %d\r\n", (int)fr);
    unmount();
    return false;
  }
  if (dropped != 0u)
  {
    printf("[sd] track list full: %lu file(s) left out\r\n", (unsigned long)dropped);
  }
  qsort(s_order, s_tracks, sizeof s_order[0], order_cmp);
  for (uint32_t i = 0; i < s_tracks; i++)
  {
    printf("[sd]   %3lu %s\r\n", (unsigned long)i + 1u, &s_names[s_order[i]]);
  }
  printf("[sd] %lu audio file(s) in the root folder, in name order\r\n", (unsigned long)s_tracks);
  set_state(MEDIA_READY);
  return true;
}

void media_power_on(void)
{
  s_powered = true;
  s_card_level = sd_card_present();
  s_card_since = HAL_GetTick() - CARD_DEBOUNCE_MS;   /* card already in: mount after the rest of CARD_SETTLE_MS */
  s_card_handled = false;
  s_mount_try = 0;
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
    s_mount_try = 0;
  }
  const uint32_t wait = !s_card_level ? CARD_DEBOUNCE_MS :
                        (s_mount_try == 0u) ? CARD_SETTLE_MS : MOUNT_RETRY_MS;
  if (s_card_handled || now - s_card_since < wait)
  {
    return;
  }
  s_card_handled = true;

  if (s_card_level)
  {
    if (s_mount_try == 0u)
    {
      printf("[sd] card inserted\r\n");
    }
    s_mount_try++;
    if (!mount_and_scan())
    {
      if (s_mount_try < MOUNT_TRIES && sd_card_present())
      {
        printf("[sd] attempt %lu of %u failed, retrying in %u ms\r\n", (unsigned long)s_mount_try,
               MOUNT_TRIES, MOUNT_RETRY_MS);
        s_card_handled = false;              /* try again after MOUNT_RETRY_MS */
        s_card_since = HAL_GetTick();
      }
      else
      {
        printf("[sd] card could not be read after %lu attempt(s)\r\n", (unsigned long)s_mount_try);
        set_state(MEDIA_ERROR);
      }
    }
    else if (s_mount_try > 1u)
    {
      printf("[sd] mounted on attempt %lu\r\n", (unsigned long)s_mount_try);
    }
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
  if (s_state != MEDIA_READY || index >= s_tracks)
  {
    return false;
  }
  const int n = snprintf(path, size, "%s%s", USERPath, &s_names[s_order[index]]);
  return n > 0 && (uint32_t)n < size;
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
  return s_tracks != 0u ? &s_names[s_order[0]] : "";
}
