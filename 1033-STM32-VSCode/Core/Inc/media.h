/**
 * @file    media.h
 * @brief   SD card handling: card detect, FatFs mount, list of audio files in the root folder.
 */
#ifndef MEDIA_H
#define MEDIA_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  MEDIA_OFF = 0,     /* extension 3V3 absent */
  MEDIA_NO_CARD,
  MEDIA_ERROR,       /* card present but init or mount failed */
  MEDIA_READY        /* mounted, root folder scanned */
} media_state_t;

void          media_power_on(void);    /* extension 3V3 came up */
void          media_power_off(void);   /* extension 3V3 went away */
void          media_poll(void);        /* card insert / removal, from the main loop */
void          media_on_card_detect(void);  /* SD_CardDet EXTI */
media_state_t media_state(void);
bool          media_changed(void);     /* true once after each state change */
uint32_t      media_track_count(void); /* .wav and .mp3 files in the root folder */
const char   *media_first_track(void); /* name of the first one by name order, or "" */
/* Name of audio file number 'index' (0-based, sorted by name: case-insensitive, digit runs
   by value) in the root folder, as a path FatFs can open. False if there is no such file. */
bool          media_track_path(uint32_t index, char *path, uint32_t size);

#endif /* MEDIA_H */
