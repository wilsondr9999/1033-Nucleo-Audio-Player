/**
 * @file    audio_out.h
 * @brief   I2S2 output (Philips I2S, 16-bit data in 32-bit slots, master) with a circular
 *          DMA buffer in two halves: while the DMA plays one half, the main loop fills the
 *          other.
 */
#ifndef AUDIO_OUT_H
#define AUDIO_OUT_H

#include <stdbool.h>
#include <stdint.h>

#define AUDIO_HALF_FRAMES 2048u   /* stereo frames per half: 46 ms at 44.1 kHz */

/* 1 = swap left and right on the way out. The TAS5825P plays the I2S left channel on OUT_A
   (SLASET9A 9.4.2.1), and this board wires OUT_A to the R+/R- terminals and OUT_B to L+/L-
   (confirmed on the board 2027-01-01 with a left-only test file). Set to 0 for a board with
   OUT_A on the L terminals. */
#define AUDIO_SWAP_LR 1

bool      audio_out_start(uint32_t sample_rate);  /* (re)starts I2S at this rate, playing silence */
void      audio_out_stop(void);
bool      audio_out_running(void);
uint32_t  audio_out_rate(void);
/* Returns the half that needs filling (AUDIO_HALF_FRAMES x {L, R} int16), or NULL.
   Write the whole half, then call audio_out_filled() once: it applies AUDIO_SWAP_LR. */
int16_t  *audio_out_next_half(void);
void      audio_out_filled(void);
uint32_t  audio_out_underruns(void);              /* halves played again because they were late */
bool      audio_out_rate_supported(uint32_t sample_rate);

#endif /* AUDIO_OUT_H */
