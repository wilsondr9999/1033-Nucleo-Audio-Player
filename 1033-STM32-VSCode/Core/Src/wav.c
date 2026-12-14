/**
 * @file    wav.c
 * @brief   WAV header parser.
 */
#include "wav.h"
#include <string.h>

#define WAVE_FORMAT_PCM        0x0001u
#define WAVE_FORMAT_EXTENSIBLE 0xFFFEu

static uint16_t le16(const uint8_t *p)
{
  return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t le32(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static FRESULT read_exact(FIL *f, void *buf, UINT n)
{
  UINT got = 0;
  FRESULT fr = f_read(f, buf, n, &got);
  return (fr == FR_OK && got != n) ? FR_INT_ERR : fr;
}

wav_status_t wav_open(FIL *f, wav_info_t *info)
{
  uint8_t hdr[12];
  bool have_fmt = false;

  memset(info, 0, sizeof *info);
  if (f_lseek(f, 0) != FR_OK || read_exact(f, hdr, sizeof hdr) != FR_OK)
  {
    return WAV_ERR_READ;
  }
  if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(&hdr[8], "WAVE", 4) != 0)
  {
    return WAV_ERR_NOT_WAV;
  }

  for (;;)
  {
    uint8_t ch[8];
    if (read_exact(f, ch, sizeof ch) != FR_OK)
    {
      return have_fmt ? WAV_ERR_NO_DATA : WAV_ERR_NO_FMT;
    }
    const uint32_t size = le32(&ch[4]);
    const FSIZE_t body = f_tell(f);

    if (memcmp(ch, "fmt ", 4) == 0)
    {
      uint8_t fmt[40] = { 0 };
      const UINT n = (size < sizeof fmt) ? (UINT)size : (UINT)sizeof fmt;
      if (size < 16u || read_exact(f, fmt, n) != FR_OK)
      {
        return WAV_ERR_NO_FMT;
      }
      info->format = le16(&fmt[0]);
      info->channels = le16(&fmt[2]);
      info->sample_rate = le32(&fmt[4]);
      info->byte_rate = le32(&fmt[8]);
      info->block_align = le16(&fmt[12]);
      info->bits = le16(&fmt[14]);
      if (info->format == WAVE_FORMAT_EXTENSIBLE && n >= 26u)
      {
        info->format = le16(&fmt[24]);   /* first two bytes of the sub-format GUID */
      }
      have_fmt = true;
    }
    else if (memcmp(ch, "data", 4) == 0)
    {
      if (!have_fmt)
      {
        return WAV_ERR_NO_FMT;
      }
      const FSIZE_t remain = f_size(f) - body;
      info->data_start = (uint32_t)body;
      info->data_size = (size > remain) ? (uint32_t)remain : size;   /* also covers size 0xFFFFFFFF */
      break;
    }

    /* next chunk: chunks are padded to an even size */
    if (f_lseek(f, body + size + (size & 1u)) != FR_OK || f_tell(f) >= f_size(f))
    {
      return have_fmt ? WAV_ERR_NO_DATA : WAV_ERR_NO_FMT;
    }
  }

  if (info->format != WAVE_FORMAT_PCM || (info->channels != 1u && info->channels != 2u) ||
      (info->bits != 16u && info->bits != 24u) ||
      info->block_align != info->channels * (info->bits / 8u) || info->sample_rate == 0u)
  {
    return WAV_ERR_FORMAT;
  }
  info->byte_rate = info->sample_rate * info->block_align;
  info->data_size -= info->data_size % info->block_align;
  return (f_lseek(f, info->data_start) == FR_OK) ? WAV_OK : WAV_ERR_READ;
}

const char *wav_status_name(wav_status_t s)
{
  switch (s)
  {
    case WAV_OK:          return "OK";
    case WAV_ERR_READ:    return "read error";
    case WAV_ERR_NOT_WAV: return "not a WAV file";
    case WAV_ERR_NO_FMT:  return "no fmt chunk";
    case WAV_ERR_NO_DATA: return "no data chunk";
    default:              return "unsupported format (PCM 16/24-bit, mono/stereo only)";
  }
}
