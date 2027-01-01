/**
 * @file    player.c
 * @brief   WAV and MP3 player: SD card -> FatFs -> (minimp3) -> I2S2 DMA -> TAS5825P.
 *
 * The main loop refills whichever half of the I2S buffer has just been played
 * (AUDIO_HALF_FRAMES frames, 46 ms at 44.1 kHz). 16-bit stereo is read straight into the
 * DMA buffer; mono is duplicated to both channels and 24-bit is cut to its top 16 bits.
 * At the end of a file the rest of the half is silence and the next file starts on the
 * following refill; files that cannot be played (unsupported WAV or MP3) are skipped.
 * MP3 is decoded frame by frame (mp3.c) straight into the half being filled.
 */
#include "player.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "main.h"
#include "mp3.h"
#include "sd_spi.h"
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
static mp3_info_t     s_mp3;
static bool           s_is_mp3;
static uint32_t       s_rate;            /* sample rate of the open track */
static uint32_t       s_total_s;
static uint32_t       s_frames_played;   /* stereo frames written for the open track */
static uint32_t       s_fill_max_us;     /* slowest MP3 refill of the open track */
static uint32_t       s_underruns0;      /* audio_out_underruns() when the track opened */
static uint32_t       s_ur_seen;         /* underruns already logged */
static uint32_t       s_open_tick;       /* HAL_GetTick() when the track opened */
static uint32_t       s_t_file_us;       /* last track change: f_open + header parse */
static uint32_t       s_t_amp_us;        /*   clocks and amplifier check */
static uint32_t       s_t_ui_us;         /*   display redraw */
static uint32_t       s_t_adv_us;        /*   whole change, including the log lines */
static uint32_t       s_amp_tick;        /* last amplifier warning poll */
static uint32_t       s_amp_log_tick;    /* last periodic amplifier status line */
static uint8_t        s_amp_warn;        /* last WARNING (0x73) value seen */
static uint8_t        s_amp_level;       /* current temperature band, 0..4 */
static uint8_t        s_amp_max;         /* highest band since power-up */
static bool           s_ui_pending;      /* playback screen still to be drawn for the open track */
static uint32_t       s_fills;           /* halves filled since the track opened */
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

static void report_track(void);

static uint32_t us_since(uint32_t t0)
{
  return (DWT->CYCCNT - t0) / (SystemCoreClock / 1000000u);
}

static void close_file(void)
{
  report_track();
  if (s_file_open)
  {
    f_close(&s_file);
    s_file_open = false;
  }
}

static uint32_t elapsed_s(void)
{
  return (s_rate != 0u) ? s_frames_played / s_rate : 0u;
}

/* Cycle counter for timing the MP3 refills. */
static void cycles_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* One line per MP3 track when it is left: refill time against the 46 ms budget. */
static void report_track(void)
{
  if (s_file_open && s_is_mp3)
  {
    printf("[mp3] slowest refill %lu.%lu ms of %lu ms, %lu bad frames, %lu underruns\r\n",
           (unsigned long)(s_fill_max_us / 1000u), (unsigned long)(s_fill_max_us % 1000u / 100u),
           (unsigned long)(AUDIO_HALF_FRAMES * 1000u / s_rate), (unsigned long)mp3_bad_frames(),
           (unsigned long)(audio_out_underruns() - s_underruns0));
  }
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
  uint32_t t0 = DWT->CYCCNT;
  s_is_mp3 = is_mp3(title);
  if (f_open(&s_file, s_path, FA_READ) != FR_OK)
  {
    printf("[play] cannot open %s\r\n", title);
    return false;
  }
  s_file_open = true;
  if (s_is_mp3)
  {
    const mp3_status_t ms = mp3_open(&s_file, &s_mp3);
    if (ms != MP3_OK || !audio_out_rate_supported(s_mp3.sample_rate))
    {
      printf("[play] skip %s: %s (%lu Hz)\r\n", title,
             ms != MP3_OK ? mp3_status_name(ms) : "sample rate not supported",
             (unsigned long)s_mp3.sample_rate);
      s_is_mp3 = false;                    /* no refill report for a file never played */
      close_file();
      return false;
    }
    s_rate = s_mp3.sample_rate;
    s_total_s = s_mp3.total_s;
  }
  else
  {
    const wav_status_t ws = wav_open(&s_file, &s_wav);
    if (ws != WAV_OK || !audio_out_rate_supported(s_wav.sample_rate))
    {
      printf("[play] skip %s: %s (%lu Hz, %u-bit, %u ch)\r\n", title,
             ws != WAV_OK ? wav_status_name(ws) : "sample rate not supported",
             (unsigned long)s_wav.sample_rate, s_wav.bits, s_wav.channels);
      close_file();
      return false;
    }
    s_rate = s_wav.sample_rate;
    s_total_s = s_wav.data_size / s_wav.byte_rate;
  }
  s_t_file_us = us_since(t0);
  t0 = DWT->CYCCNT;
  if (!clocks_and_amp(s_rate))
  {
    close_file();
    s_state = PLAYER_ERROR;
    ui_message("AMPLIFIER ERROR", "TAS5825P not responding", true);
    return false;
  }

  s_t_amp_us = us_since(t0);
  s_bytes_left = s_wav.data_size;
  s_track_ended = false;
  s_shown_s = 0;
  s_frames_played = 0;
  s_fill_max_us = 0;
  s_underruns0 = audio_out_underruns();
  const uint32_t total = s_total_s;
  if (s_is_mp3)
  {
    printf("[play] %lu: %s, MP3 %lu Hz %u kb/s %s, ID3 %lu bytes, %s, %lu:%02lu\r\n",
           (unsigned long)index + 1u, title, (unsigned long)s_mp3.sample_rate, s_mp3.bitrate_kbps,
           s_mp3.channels == 2u ? "stereo" : "mono", (unsigned long)s_mp3.id3_bytes,
           s_mp3.has_xing ? "Xing/Info" : "no Xing", (unsigned long)(total / 60u),
           (unsigned long)(total % 60u));
  }
  else
  {
    printf("[play] %lu: %s, %lu Hz %u-bit %s, %lu:%02lu\r\n", (unsigned long)index + 1u, title,
           (unsigned long)s_wav.sample_rate, s_wav.bits, s_wav.channels == 2u ? "stereo" : "mono",
           (unsigned long)(total / 60u), (unsigned long)(total % 60u));
  }
  /* The screen is drawn after the track's first refill (player_poll): drawing it here made the
     track change longer than one 46 ms half and the audio underran once per change. */
  s_ui_pending = true;
  s_fills = 0;
  s_open_tick = HAL_GetTick();
  return true;
}

/* Draw the playback screen of the open track (deferred from open_track). */
static void draw_pending_screen(void)
{
  s_ui_pending = false;
  const uint32_t t0 = DWT->CYCCNT;
  ui_amp_temp(s_amp_level);                /* remembered, shown by the screen draw */
  ui_now_playing(title_of(s_path), elapsed_s(), s_total_s);
  if (s_state == PLAYER_PAUSED)
  {
    ui_paused(true);
  }
  s_t_ui_us = us_since(t0);
}

/* Card pulled out: a read fails at once, but card detect is debounced (media.c), so stop here
   instead of trying every other track on a card that is gone. The media state change that
   follows shows the no-card screen; a re-inserted card starts playback again (app.c). */
#define REMOVAL_CHECK_MS 20u

static bool stopped_for_removal(void)
{
  /* the pin must read "no card" for REMOVAL_CHECK_MS: a flicker on a seated card (the push-push
     slot's contacts) must not stop playback, since nothing would restart it */
  for (uint32_t ms = 0; ms <= REMOVAL_CHECK_MS; ms++)
  {
    if (sd_card_present())
    {
      return false;
    }
    if (ms < REMOVAL_CHECK_MS)
    {
      HAL_Delay(1);
    }
  }
  close_file();
  tas_shutdown();
  audio_out_stop();
  s_state = PLAYER_STOPPED;
  printf("[play] card removed, playback stopped\r\n");
  return true;
}

/* Open the next playable file after 'from' (wrapping); stop if none of them plays. */
static void advance_from(uint32_t from)
{
  const uint32_t t_adv = DWT->CYCCNT;
  const uint32_t n = media_track_count();
  if (stopped_for_removal())
  {
    return;
  }
  close_file();
  for (uint32_t i = 1; i <= n && s_state != PLAYER_ERROR; i++)
  {
    if (stopped_for_removal())
    {
      return;
    }
    const uint32_t t = (from + i) % n;
    if (open_track(t))
    {
      s_track = t;
      s_t_adv_us = us_since(t_adv);
      return;
    }
  }
  if (s_state != PLAYER_ERROR)
  {
    printf("[play] no playable files\r\n");
    s_state = PLAYER_NOTHING_PLAYABLE;
    ui_message("NO PLAYABLE FILES", "WAV PCM 16/24-bit or MP3", false);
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
  s_fills++;
  if (s_state == PLAYER_PLAYING && s_file_open && !s_track_ended)
  {
    if (s_is_mp3)
    {
      const uint32_t t0 = DWT->CYCCNT;
      done = mp3_read(&s_file, half, AUDIO_HALF_FRAMES);
      const uint32_t us = (DWT->CYCCNT - t0) / (SystemCoreClock / 1000000u);
      if (us > s_fill_max_us)
      {
        s_fill_max_us = us;
      }
      if (done < AUDIO_HALF_FRAMES)
      {
        s_track_ended = true;              /* next file opens on the following refill */
      }
    }
    else
    {
      done = read_frames(half, AUDIO_HALF_FRAMES);
      if (s_bytes_left == 0u)
      {
        s_track_ended = true;
      }
    }
    s_frames_played += done;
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
  cycles_init();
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

/* One line per underrun: where in the track it happened, and what the last track change cost. */
static void log_underruns(void)
{
  const uint32_t ur = audio_out_underruns();
  if (ur < s_ur_seen)
  {
    s_ur_seen = ur;                        /* I2S was restarted, counter reset */
  }
  if (ur == s_ur_seen)
  {
    return;
  }
  s_ur_seen = ur;
  const uint32_t pos_ms = (s_rate != 0u) ? (uint32_t)((uint64_t)s_frames_played * 1000u / s_rate) : 0u;
  printf("[audio] underrun %lu: track %lu at %lu.%03lu s, %lu ms after open; last change %lu ms "
         "(file %lu, amp %lu), last screen draw %lu\r\n",
         (unsigned long)ur, (unsigned long)s_track + 1u, (unsigned long)(pos_ms / 1000u),
         (unsigned long)(pos_ms % 1000u), (unsigned long)(HAL_GetTick() - s_open_tick),
         (unsigned long)(s_t_adv_us / 1000u), (unsigned long)(s_t_file_us / 1000u),
         (unsigned long)(s_t_amp_us / 1000u), (unsigned long)(s_t_ui_us / 1000u));
}

#define AMP_POLL_MS 1000u
#define AMP_LOG_MS  60000u

static const char *const s_band[5] = { "below 112 C", "above 112 C", "above 122 C", "above 134 C",
                                       "above 146 C" };

/* Once a second while the amplifier runs: read FAULT/WARNING (0x70..0x73). The warnings latch,
   so a set bit is cleared afterwards (FAULT_CLEAR) and the next read shows whether it is still
   there. Changes are logged at once, a status line every minute. */
static void amp_monitor(void)
{
  const uint32_t now = HAL_GetTick();
  if (!tas_is_running() || now - s_amp_tick < AMP_POLL_MS)
  {
    return;
  }
  s_amp_tick = now;
  tas_faults_t f;
  if (tas_read_faults(&f) != HAL_OK)
  {
    return;
  }
  const uint8_t ot = f.warning & 0x0Fu;
  uint8_t level = 0;
  while (level < 4u && (ot >> level) != 0u)
  {
    level++;                               /* highest OTW level bit set */
  }
  if (level > s_amp_max)
  {
    s_amp_max = level;
  }
  if (level != s_amp_level)
  {
    printf("[amp] die temperature now %s (WARNING 0x%02X)\r\n", s_band[level], f.warning);
    s_amp_level = level;
    ui_amp_temp(level);
  }
  if ((f.warning & 0x30u) != (s_amp_warn & 0x30u) && (f.warning & 0x30u) != 0u)
  {
    /* CH1 is OUT_A, wired to the R terminals; CH2 is OUT_B, the L terminals (audio_out.h) */
    printf("[amp] cycle-by-cycle current limit warning:%s%s\r\n",
           (f.warning & 0x20u) ? " right (OUT_A)" : "", (f.warning & 0x10u) ? " left (OUT_B)" : "");
  }
  if ((f.chan | f.global1 | f.global2) != 0u)
  {
    printf("[amp] fault: chan 0x%02X global1 0x%02X global2 0x%02X\r\n", f.chan, f.global1, f.global2);
  }
  s_amp_warn = f.warning;
  if ((f.warning | f.chan | f.global1 | f.global2) != 0u)
  {
    (void)tas_clear_faults();
  }
  if (now - s_amp_log_tick >= AMP_LOG_MS)
  {
    s_amp_log_tick = now;
    printf("[amp] status: die %s, highest since power-up %s, volume %d.%d dB\r\n", s_band[level],
           s_band[s_amp_max], tas_volume() / 2, (tas_volume() % 2) ? 5 : 0);
  }
}

void player_poll(void)
{
  amp_monitor();
  if (s_state == PLAYER_PLAYING || s_state == PLAYER_PAUSED)
  {
    log_underruns();
  }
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

  /* Screen draw (~36 ms) right after the second refill of the new track: the first one can be
     late after the change itself, the second starts on time and leaves most of a half free. */
  if ((s_state == PLAYER_PLAYING || s_state == PLAYER_PAUSED) && s_file_open && s_ui_pending &&
      half != NULL && s_fills >= 2u)
  {
    draw_pending_screen();
    return;
  }

  if ((s_state == PLAYER_PLAYING || s_state == PLAYER_PAUSED) && s_file_open)
  {
    const uint32_t e = elapsed_s();
    if (e != s_shown_s)
    {
      s_shown_s = e;
      ui_progress(e, s_total_s);
    }
  }
}

player_state_t player_state(void)
{
  return s_state;
}
