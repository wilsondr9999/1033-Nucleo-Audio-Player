/**
 * @file    player.c
 * @brief   WAV player: SD card -> FatFs -> I2S2 DMA -> TAS5825P.
 *
 * The main loop refills whichever half of the I2S buffer has just been played
 * (AUDIO_HALF_FRAMES frames, 46 ms at 44.1 kHz). 16-bit stereo is read straight into the
 * DMA buffer; mono is duplicated to both channels and 24-bit is cut to its top 16 bits.
 * At the end of a file the rest of the half is silence and the next file starts on the
 * following refill; files that cannot be played (MP3 for now, unsupported WAV) are skipped.
 */
#include "player.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "main.h"
#include "audio_out.h"
#include "ff.h"
#include "media.h"
#include "tas5825p.h"
#include "ui.h"
#include "wav.h"

#define MAX_BLOCK_ALIGN 6u   /* 24-bit stereo */

static player_state_t s_state;
static FIL            s_file;
static bool           s_file_open;
static wav_info_t     s_wav;
static uint32_t       s_track;           /* index into the root folder's audio files */
static uint32_t       s_bytes_left;
static uint32_t       s_shown_s;
static bool           s_track_ended;
static char           s_path[_MAX_LFN + 8];
static uint8_t        s_scratch[AUDIO_HALF_FRAMES * MAX_BLOCK_ALIGN];

static const char *title_of(const char *path)
{
  const char *slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}

static bool is_mp3(const char *name)
{
  const char *dot = strrchr(name, '.');
  return dot != NULL && tolower((unsigned char)dot[1]) == 'm' && tolower((unsigned char)dot[2]) == 'p' &&
         dot[3] == '3' && dot[4] == '\0';
}

static void close_file(void)
{
  if (s_file_open)
  {
    f_close(&s_file);
    s_file_open = false;
  }
}

static uint32_t elapsed_s(void)
{
  return (s_wav.byte_rate != 0u) ? (s_wav.data_size - s_bytes_left) / s_wav.byte_rate : 0u;
}

/* Make sure I2S runs at 'rate' and the amplifier is in Play. */
static bool clocks_and_amp(uint32_t rate)
{
  if (audio_out_running() && audio_out_rate() == rate && tas_is_running())
  {
    return true;
  }
  if (tas_is_running())
  {
    (void)tas_hiz();                       /* outputs off while the clocks change */
    if (!audio_out_start(rate) || tas_play(rate) != HAL_OK)
    {
      return false;
    }
    return true;
  }
  if (!audio_out_start(rate))
  {
    return false;
  }
  HAL_Delay(2);                            /* clocks running before the DSP is enabled */
  if (tas_start(rate) != HAL_OK)
  {
    printf("[amp] TAS5825P start failed\r\n");
    audio_out_stop();
    return false;
  }
  printf("[amp] TAS5825P in Play (answered %lu ms after PDN high), volume %d.%d dB\r\n",
         (unsigned long)tas_wake_ms(), tas_volume() / 2, (tas_volume() % 2) ? 5 : 0);
  return true;
}

/* Open track 'index'. False if it cannot be played (the caller moves on). */
static bool open_track(uint32_t index)
{
  if (!media_track_path(index, s_path, sizeof s_path))
  {
    return false;
  }
  const char *title = title_of(s_path);
  if (is_mp3(title))
  {
    printf("[play] skip %s: MP3 decoding not implemented yet\r\n", title);
    return false;
  }
  if (f_open(&s_file, s_path, FA_READ) != FR_OK)
  {
    printf("[play] cannot open %s\r\n", title);
    return false;
  }
  s_file_open = true;
  const wav_status_t ws = wav_open(&s_file, &s_wav);
  if (ws != WAV_OK || !audio_out_rate_supported(s_wav.sample_rate))
  {
    printf("[play] skip %s: %s (%lu Hz, %u-bit, %u ch)\r\n", title,
           ws != WAV_OK ? wav_status_name(ws) : "sample rate not supported",
           (unsigned long)s_wav.sample_rate, s_wav.bits, s_wav.channels);
    close_file();
    return false;
  }
  if (!clocks_and_amp(s_wav.sample_rate))
  {
    close_file();
    s_state = PLAYER_ERROR;
    ui_message("AMPLIFIER ERROR", "TAS5825P not responding", true);
    return false;
  }

  s_bytes_left = s_wav.data_size;
  s_track_ended = false;
  s_shown_s = 0;
  const uint32_t total = s_wav.data_size / s_wav.byte_rate;
  printf("[play] %lu: %s, %lu Hz %u-bit %s, %lu:%02lu\r\n", (unsigned long)index + 1u, title,
         (unsigned long)s_wav.sample_rate, s_wav.bits, s_wav.channels == 2u ? "stereo" : "mono",
         (unsigned long)(total / 60u), (unsigned long)(total % 60u));
  ui_now_playing(title, 0, total);
  if (s_state == PLAYER_PAUSED)
  {
    ui_paused(true);
  }
  return true;
}

/* Open the next playable file after 'from' (wrapping); stop if none of them plays. */
static void advance_from(uint32_t from)
{
  const uint32_t n = media_track_count();
  close_file();
  for (uint32_t i = 1; i <= n && s_state != PLAYER_ERROR; i++)
  {
    const uint32_t t = (from + i) % n;
    if (open_track(t))
    {
      s_track = t;
      return;
    }
  }
  if (s_state != PLAYER_ERROR)
  {
    printf("[play] no playable files\r\n");
    s_state = PLAYER_NOTHING_PLAYABLE;
    ui_message("NO PLAYABLE FILES", "WAV: PCM 16/24-bit only", false);
  }
  tas_shutdown();
  audio_out_stop();
}

/* Fill 'frames' stereo frames at 'out' from the file. Returns the number of frames written. */
static uint32_t read_frames(int16_t *out, uint32_t frames)
{
  const uint32_t ba = s_wav.block_align;
  uint32_t want = s_bytes_left / ba;
  if (want > frames)
  {
    want = frames;
  }
  if (want == 0u)
  {
    return 0;
  }
  UINT got = 0;
  const bool direct = (s_wav.channels == 2u && s_wav.bits == 16u);
  uint8_t *dst = direct ? (uint8_t *)out : s_scratch;
  if (f_read(&s_file, dst, (UINT)(want * ba), &got) != FR_OK)
  {
    printf("[play] read error\r\n");
    s_bytes_left = 0;
    return 0;
  }
  const uint32_t n = got / ba;
  s_bytes_left -= n * ba;
  if (n < want)
  {
    s_bytes_left = 0;                      /* file shorter than its header said */
  }

  if (!direct)
  {
    const uint8_t *p = s_scratch;
    for (uint32_t i = 0; i < n; i++)
    {
      int16_t l, r;
      if (s_wav.bits == 16u)
      {
        l = (int16_t)(p[0] | (p[1] << 8));
        r = (s_wav.channels == 2u) ? (int16_t)(p[2] | (p[3] << 8)) : l;
      }
      else   /* 24-bit: keep the top 16 bits */
      {
        l = (int16_t)(p[1] | (p[2] << 8));
        r = (s_wav.channels == 2u) ? (int16_t)(p[4] | (p[5] << 8)) : l;
      }
      out[2u * i] = l;
      out[2u * i + 1u] = r;
      p += ba;
    }
  }
  return n;
}

static void fill(int16_t *half)
{
  uint32_t done = 0;
  if (s_state == PLAYER_PLAYING && s_file_open && !s_track_ended)
  {
    done = read_frames(half, AUDIO_HALF_FRAMES);
    if (s_bytes_left == 0u)
    {
      s_track_ended = true;                /* next file opens on the following refill */
    }
  }
  if (done < AUDIO_HALF_FRAMES)
  {
    memset(&half[2u * done], 0, (AUDIO_HALF_FRAMES - done) * 2u * sizeof(int16_t));
  }
}

void player_start(void)
{
  if (s_state == PLAYER_PLAYING || s_state == PLAYER_PAUSED)
  {
    return;
  }
  if (media_track_count() == 0u)
  {
    return;
  }
  s_state = PLAYER_PLAYING;
  advance_from(media_track_count() - 1u);  /* i.e. start at file 0 */
  if (s_state == PLAYER_PLAYING)
  {
    (void)tas_mute(false);
  }
}

void player_stop(void)
{
  close_file();
  tas_shutdown();
  audio_out_stop();
  if (s_state != PLAYER_STOPPED)
  {
    printf("[play] stopped\r\n");
  }
  s_state = PLAYER_STOPPED;
}

void player_power_lost(void)
{
  s_file_open = false;                     /* the card is gone with the 3V3 */
  tas_pdn_low();
  audio_out_stop();
  s_state = PLAYER_STOPPED;
}

void player_card_removed(void)
{
  s_file_open = false;                     /* the file system is already unmounted */
  player_stop();
}

void player_toggle_pause(void)
{
  if (s_state == PLAYER_PLAYING)
  {
    s_state = PLAYER_PAUSED;
    (void)tas_mute(true);                  /* volume ramps down; silence follows */
    ui_paused(true);
    printf("[play] paused\r\n");
  }
  else if (s_state == PLAYER_PAUSED)
  {
    s_state = PLAYER_PLAYING;
    (void)tas_mute(false);
    ui_paused(false);
    printf("[play] playing\r\n");
  }
  else if (s_state == PLAYER_STOPPED || s_state == PLAYER_NOTHING_PLAYABLE)
  {
    s_state = PLAYER_STOPPED;
    player_start();
  }
}

void player_next(void)
{
  if (s_state != PLAYER_PLAYING && s_state != PLAYER_PAUSED)
  {
    return;
  }
  const bool paused = (s_state == PLAYER_PAUSED);
  (void)tas_mute(true);
  advance_from(s_track);
  if (s_state == PLAYER_PLAYING && !paused)
  {
    (void)tas_mute(false);
  }
}

void player_on_fault(void)
{
  tas_faults_t f;
  if (tas_is_running() && tas_read_faults(&f) == HAL_OK)
  {
    printf("[amp] FAULTZ: chan 0x%02X global1 0x%02X global2 0x%02X warning 0x%02X, clearing\r\n",
           f.chan, f.global1, f.global2, f.warning);
    (void)tas_clear_faults();
  }
}

void player_poll(void)
{
  int16_t *half = audio_out_next_half();
  if (half != NULL)
  {
    fill(half);
    audio_out_filled();
  }

  if (s_state == PLAYER_PLAYING && s_track_ended)
  {
    advance_from(s_track);
  }

  if ((s_state == PLAYER_PLAYING || s_state == PLAYER_PAUSED) && s_file_open)
  {
    const uint32_t e = elapsed_s();
    if (e != s_shown_s)
    {
      s_shown_s = e;
      ui_progress(e, s_wav.data_size / s_wav.byte_rate);
    }
  }
}

player_state_t player_state(void)
{
  return s_state;
}
