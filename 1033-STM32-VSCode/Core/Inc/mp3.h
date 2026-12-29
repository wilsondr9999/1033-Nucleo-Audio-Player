/**
 * @file    mp3.h
 * @brief   MP3 (MPEG Layer III) streaming decoder for the player, built on minimp3.
 *
 * One file at a time. mp3_open skips ID3v2 tags, finds the first frame and reads the
 * LAME/Xing header (if any) for the duration; mp3_read then decodes frame by frame into
 * 16-bit stereo (mono is duplicated to both channels).
 *
 * mp3_read needs about 16.6 KB of stack (minimp3's per-frame scratch), so it must be
 * called from the main loop, never from an interrupt.
 */
#ifndef MP3_H
#define MP3_H

#include <stdbool.h>
#include <stdint.h>
#include "ff.h"

typedef struct
{
  uint32_t sample_rate;
  uint16_t channels;      /* 1 or 2, as in the file; output is always stereo */
  uint16_t bitrate_kbps;  /* first frame's */
  uint32_t total_s;       /* from the Xing/Info frame count, else estimated from the bitrate */
  uint32_t audio_start;   /* file offset of the first frame (after the ID3v2 tag) */
  uint32_t id3_bytes;
  bool     has_xing;      /* LAME/Xing "Xing" or "Info" header present */
} mp3_info_t;

typedef enum
{
  MP3_OK = 0,
  MP3_ERR_READ,
  MP3_ERR_NO_FRAME,       /* no MPEG audio frame found */
  MP3_ERR_LAYER           /* MPEG Layer I or II: only Layer III is decoded */
} mp3_status_t;

mp3_status_t mp3_open(FIL *f, mp3_info_t *info);
/* Decodes up to 'frames' stereo frames into out ({L, R} int16). Returns fewer only at the
   end of the file. */
uint32_t     mp3_read(FIL *f, int16_t *out, uint32_t frames);
const char  *mp3_status_name(mp3_status_t s);
uint32_t     mp3_bad_frames(void);   /* frames that decoded to nothing since mp3_open */

#endif /* MP3_H */
