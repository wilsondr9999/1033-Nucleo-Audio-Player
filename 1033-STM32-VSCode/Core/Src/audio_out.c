/**
 * @file    audio_out.c
 * @brief   I2S2 circular DMA output in two halves.
 *
 * I2S2 is clocked from SYSCLK (170 MHz); the HAL picks the nearest divider, so 44.1 kHz
 * plays at 44.27 kHz (+0.39 %) and 48 kHz at 47.86 kHz (-0.29 %) (1033 Pin Plan, clock
 * notes).
 */
#include "audio_out.h"
#include <string.h>
#include "main.h"

extern I2S_HandleTypeDef hi2s2;

static int16_t           s_buf[2u * AUDIO_HALF_FRAMES * 2u];   /* two halves of L/R frames */
static volatile int8_t   s_need = -1;     /* half to fill: 0, 1, or -1 for none */
static volatile uint32_t s_underruns;
static volatile bool     s_pending;       /* a half was requested and is not filled yet */
static bool              s_running;
static uint32_t          s_rate;
static int8_t            s_filling = -1;  /* half handed out by audio_out_next_half() */

bool audio_out_rate_supported(uint32_t sample_rate)
{
  return sample_rate == 44100u || sample_rate == 48000u || sample_rate == 32000u ||
         sample_rate == 22050u || sample_rate == 16000u;
}

static uint32_t hal_freq(uint32_t rate)
{
  switch (rate)
  {
    case 48000u: return I2S_AUDIOFREQ_48K;
    case 32000u: return I2S_AUDIOFREQ_32K;
    case 22050u: return I2S_AUDIOFREQ_22K;
    case 16000u: return I2S_AUDIOFREQ_16K;
    default:     return I2S_AUDIOFREQ_44K;
  }
}

static void request(int8_t half)
{
  if (s_pending)
  {
    s_underruns++;    /* the main loop has not filled the previous half yet */
  }
  s_need = half;
  s_pending = true;
}

void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s == &hi2s2)
  {
    request(0);       /* first half has been sent: refill it */
  }
}

void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s == &hi2s2)
  {
    request(1);
  }
}

bool audio_out_start(uint32_t sample_rate)
{
  audio_out_stop();
  memset(s_buf, 0, sizeof s_buf);
  hi2s2.Init.AudioFreq = hal_freq(sample_rate);
  if (HAL_I2S_Init(&hi2s2) != HAL_OK)
  {
    return false;
  }
  s_need = -1;
  s_pending = false;
  s_underruns = 0;
  if (HAL_I2S_Transmit_DMA(&hi2s2, (uint16_t *)s_buf, (uint16_t)(sizeof s_buf / sizeof s_buf[0])) != HAL_OK)
  {
    return false;
  }
  s_rate = sample_rate;
  s_running = true;
  return true;
}

void audio_out_stop(void)
{
  if (s_running)
  {
    HAL_I2S_DMAStop(&hi2s2);
    s_running = false;
  }
  s_need = -1;
  s_pending = false;
}

bool audio_out_running(void)
{
  return s_running;
}

uint32_t audio_out_rate(void)
{
  return s_rate;
}

int16_t *audio_out_next_half(void)
{
  const int8_t h = s_need;
  if (!s_running || h < 0)
  {
    return NULL;
  }
  s_filling = h;
  return &s_buf[(uint32_t)h * AUDIO_HALF_FRAMES * 2u];
}

void audio_out_filled(void)
{
#if AUDIO_SWAP_LR
  if (s_filling >= 0)
  {
    int16_t *p = &s_buf[(uint32_t)s_filling * AUDIO_HALF_FRAMES * 2u];
    for (uint32_t i = 0; i < AUDIO_HALF_FRAMES; i++, p += 2)
    {
      const int16_t l = p[0];
      p[0] = p[1];
      p[1] = l;
    }
  }
#endif
  __disable_irq();
  if (s_need == s_filling)      /* a newer request (the other half) is kept */
  {
    s_need = -1;
    s_pending = false;
  }
  __enable_irq();
  s_filling = -1;
}

uint32_t audio_out_underruns(void)
{
  return s_underruns;
}
