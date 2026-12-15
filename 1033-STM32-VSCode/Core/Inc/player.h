/**
 * @file    player.h
 * @brief   Plays the audio files in the SD card's root folder in name order, looping: WAV now,
 *          MP3 skipped until the decoder is added.
 */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>

typedef enum
{
  PLAYER_STOPPED = 0,
  PLAYER_PLAYING,
  PLAYER_PAUSED,
  PLAYER_NOTHING_PLAYABLE,
  PLAYER_ERROR
} player_state_t;

void           player_start(void);       /* begin at the first file (power and card OK) */
void           player_stop(void);        /* amplifier shut down properly, I2S stopped */
void           player_power_lost(void);  /* extension 3V3 gone: no I2C, just stop */
void           player_card_removed(void);/* card pulled out while playing */
void           player_poll(void);        /* refill the audio buffer, update the display */
void           player_toggle_pause(void);
void           player_next(void);
void           player_on_fault(void);    /* TAS5825P FAULTZ went low */
player_state_t player_state(void);

#endif /* PLAYER_H */
