/**
 * @file    mp3.c
 * @brief   MP3 streaming decoder (minimp3). Compiled at -O2 in every build type (CMakeLists).
 *
 * The input buffer always holds at least MP3_IN_KEEP bytes ahead of the decode position
 * (until the end of the file): minimp3 only accepts a frame once it also sees the next
 * frame's header, and a 320 kb/s frame at 32 kHz is 1441 bytes.
 */
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "minimp3.h"

#include "mp3.h"
#include <string.h>

#define MP3_IN_BUF   4096u
#define MP3_IN_KEEP  2048u

static mp3dec_t  s_dec;                                     /* ~6.7 KB decoder state */
static uint8_t   s_in[MP3_IN_BUF];
static uint32_t  s_in_len;                                  /* valid bytes in s_in */
static uint32_t  s_in_pos;                                  /* decode position in s_in */
static bool      s_eof;                                     /* file fully read into s_in */
static int16_t   s_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];      /* one decoded frame */
static uint32_t  s_pcm_n;                                   /* samples per channel in s_pcm */
static uint32_t  s_pcm_pos;                                 /* next unread sample frame */
static uint16_t  s_pcm_ch;
static uint32_t  s_rate;
static uint32_t  s_bad;

static uint32_t be32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* Move the unread bytes to the front and top the buffer up from the file. */
static bool refill(FIL *f)
{
  if (s_eof)
  {
    return true;
  }
  if (s_in_pos > 0u)
  {
    s_in_len -= s_in_pos;
    memmove(s_in, &s_in[s_in_pos], s_in_len);
    s_in_pos = 0;
  }
  UINT got = 0;
  if (f_read(f, &s_in[s_in_len], (UINT)(MP3_IN_BUF - s_in_len), &got) != FR_OK)
  {
    s_eof = true;
    return false;
  }
  s_in_len += got;
  if (s_in_len < MP3_IN_BUF)
  {
    s_eof = true;
  }
  return true;
}

/* Bytes of the ID3v2 tag at the start of the file (0 if none). */
static uint32_t id3v2_size(const uint8_t *h)
{
  if (memcmp(h, "ID3", 3) != 0 || ((h[6] | h[7] | h[8] | h[9]) & 0x80u) != 0u)
  {
    return 0;
  }
  uint32_t size = ((uint32_t)h[6] << 21) | ((uint32_t)h[7] << 14) | ((uint32_t)h[8] << 7) | h[9];
  size += 10u;
  if ((h[5] & 0x10u) != 0u)
  {
    size += 10u;                                            /* footer present */
  }
  return size;
}

/* Frame count from a Xing/Info header in the frame at 'hdr' (frame_bytes long), or -1. */
static int32_t xing_frames(const uint8_t *hdr, uint32_t frame_bytes)
{
  const bool mpeg1 = (hdr[1] & 0x08u) != 0u;
  const bool mono = (hdr[3] >> 6) == 3u;
  const uint32_t off = 4u + (mpeg1 ? (mono ? 17u : 32u) : (mono ? 9u : 17u));
  if (off + 12u > frame_bytes)
  {
    return -1;
  }
  const uint8_t *x = &hdr[off];
  if (memcmp(x, "Xing", 4) != 0 && memcmp(x, "Info", 4) != 0)
  {
    return -1;
  }
  return ((be32(&x[4]) & 1u) != 0u) ? (int32_t)be32(&x[8]) : 0;
}

mp3_status_t mp3_open(FIL *f, mp3_info_t *info)
{
  memset(info, 0, sizeof *info);
  mp3dec_init(&s_dec);
  s_in_len = s_in_pos = 0;
  s_eof = false;
  s_pcm_n = s_pcm_pos = 0;
  s_bad = 0;

  /* ID3v2 tags (possibly more than one in a row) */
  uint32_t start = 0;
  for (int n = 0; n < 4; n++)
  {
    uint8_t h[10];
    UINT got = 0;
    if (f_lseek(f, start) != FR_OK || f_read(f, h, sizeof h, &got) != FR_OK)
    {
      return MP3_ERR_READ;
    }
    const uint32_t sz = (got == sizeof h) ? id3v2_size(h) : 0u;
    if (sz == 0u)
    {
      break;
    }
    start += sz;
  }
  info->id3_bytes = start;
  if (f_lseek(f, start) != FR_OK || !refill(f))
  {
    return MP3_ERR_READ;
  }

  /* first frame: header only (pcm NULL), so nothing is decoded yet */
  mp3dec_frame_info_t fi;
  int spf = 0;
  for (int tries = 0; tries < 64; tries++)
  {
    spf = mp3dec_decode_frame(&s_dec, &s_in[s_in_pos], (int)(s_in_len - s_in_pos), NULL, &fi);
    if (spf > 0)
    {
      break;
    }
    if (fi.frame_bytes == 0 && s_eof)
    {
      return MP3_ERR_NO_FRAME;
    }
    s_in_pos += (uint32_t)fi.frame_bytes;                   /* skip what is not a frame */
    if (!refill(f))
    {
      return MP3_ERR_READ;
    }
  }
  if (spf <= 0)
  {
    return MP3_ERR_NO_FRAME;
  }
  if (fi.layer != 3)
  {
    return MP3_ERR_LAYER;
  }

  const uint8_t *hdr = &s_in[s_in_pos + (uint32_t)fi.frame_offset];
  const uint32_t frame_len = (uint32_t)(fi.frame_bytes - fi.frame_offset);
  info->sample_rate = (uint32_t)fi.hz;
  info->channels = (uint16_t)fi.channels;
  info->bitrate_kbps = (uint16_t)fi.bitrate_kbps;
  info->audio_start = start + s_in_pos + (uint32_t)fi.frame_offset;
  s_rate = info->sample_rate;

  const int32_t xf = xing_frames(hdr, frame_len);
  if (xf >= 0)
  {
    info->has_xing = true;
    s_in_pos += (uint32_t)fi.frame_bytes;                   /* the Info frame carries no audio */
  }
  else
  {
    s_in_pos += (uint32_t)fi.frame_offset;                  /* decode starts at this frame */
  }
  if (xf > 0)
  {
    info->total_s = (uint32_t)(((uint64_t)xf * (uint32_t)spf) / info->sample_rate);
  }
  else if (info->bitrate_kbps != 0u)
  {
    const uint32_t bytes = (uint32_t)(f_size(f) - info->audio_start);
    info->total_s = (uint32_t)(((uint64_t)bytes * 8u) / ((uint32_t)info->bitrate_kbps * 1000u));
  }
  return MP3_OK;
}

uint32_t mp3_read(FIL *f, int16_t *out, uint32_t frames)
{
  uint32_t done = 0;
  int idle = 0;                                             /* decode calls without output */

  while (done < frames)
  {
    if (s_pcm_pos < s_pcm_n)
    {
      uint32_t n = s_pcm_n - s_pcm_pos;
      if (n > frames - done)
      {
        n = frames - done;
      }
      const int16_t *p = &s_pcm[s_pcm_pos * s_pcm_ch];
      int16_t *o = &out[2u * done];
      if (s_pcm_ch == 2u)
      {
        memcpy(o, p, n * 2u * sizeof(int16_t));
      }
      else
      {
        for (uint32_t i = 0; i < n; i++)
        {
          o[2u * i] = o[2u * i + 1u] = p[i];
        }
      }
      s_pcm_pos += n;
      done += n;
      continue;
    }

    if (!s_eof && s_in_len - s_in_pos < MP3_IN_KEEP)
    {
      (void)refill(f);
    }
    if (s_in_pos >= s_in_len || idle >= 16)
    {
      break;                                                /* end of file */
    }

    mp3dec_frame_info_t fi;
    const int n = mp3dec_decode_frame(&s_dec, &s_in[s_in_pos], (int)(s_in_len - s_in_pos), s_pcm, &fi);
    if (fi.frame_bytes == 0)
    {
      if (s_eof)
      {
        break;                                              /* only a partial frame is left */
      }
      (void)refill(f);
      idle++;
      continue;
    }
    s_in_pos += (uint32_t)fi.frame_bytes;
    if (n > 0 && (uint32_t)fi.hz == s_rate)
    {
      s_pcm_n = (uint32_t)n;
      s_pcm_pos = 0;
      s_pcm_ch = (uint16_t)fi.channels;
      idle = 0;
    }
    else
    {
      if (n > 0 || fi.frame_offset == 0)
      {
        s_bad++;                                            /* a frame that gave no audio */
      }
      idle++;
    }
  }
  return done;
}

uint32_t mp3_bad_frames(void)
{
  return s_bad;
}

const char *mp3_status_name(mp3_status_t s)
{
  switch (s)
  {
    case MP3_OK:           return "OK";
    case MP3_ERR_READ:     return "read error";
    case MP3_ERR_NO_FRAME: return "no MPEG audio frame found";
    default:               return "MPEG Layer I/II (only Layer III is supported)";
  }
}
