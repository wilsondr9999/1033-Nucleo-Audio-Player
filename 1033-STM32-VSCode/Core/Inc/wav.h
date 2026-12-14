/**
 * @file    wav.h
 * @brief   WAV (RIFF/WAVE) header parser: PCM and WAVE_FORMAT_EXTENSIBLE with PCM sub-format.
 */
#ifndef WAV_H
#define WAV_H

#include <stdbool.h>
#include <stdint.h>
#include "ff.h"

typedef struct
{
  uint16_t format;       /* 1 = PCM (also for EXTENSIBLE with a PCM sub-format) */
  uint16_t channels;
  uint32_t sample_rate;
  uint32_t byte_rate;
  uint16_t block_align;  /* bytes per frame */
  uint16_t bits;
  uint32_t data_start;   /* file offset of the first sample */
  uint32_t data_size;    /* bytes of sample data */
} wav_info_t;

typedef enum
{
  WAV_OK = 0,
  WAV_ERR_READ,
  WAV_ERR_NOT_WAV,       /* no RIFF/WAVE header */
  WAV_ERR_NO_FMT,
  WAV_ERR_NO_DATA,
  WAV_ERR_FORMAT         /* not PCM, or channels/bits not supported */
} wav_status_t;

/* Parses the header and leaves the file positioned at the first sample. Accepts PCM with
   1 or 2 channels and 16 or 24 bits; the sample rate is checked by the caller. */
wav_status_t wav_open(FIL *f, wav_info_t *info);
const char  *wav_status_name(wav_status_t s);

#endif /* WAV_H */
