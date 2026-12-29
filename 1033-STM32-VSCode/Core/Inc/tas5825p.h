/**
 * @file    tas5825p.h
 * @brief   TI TAS5825P stereo Class-D amplifier on I2C3 (7-bit address 0x4C: ADR tied to
 *          GND through R20, 0 R), PDN on PB14 (Aud_PDN), FAULTZ on its GPIO0 to PC4 (Aud_FAULT).
 *
 * Registers and start-up/shutdown sequences from TI SLASET9A (Jan 2023), sections 9.5.3
 * and 9.6. All registers used here are in book 0, page 0.
 */
#ifndef TAS5825P_H
#define TAS5825P_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32g4xx_hal.h"

#define TAS_I2C_ADDR_7BIT 0x4Cu

uint32_t tas_wake_ms(void);   /* PDN high to first I2C answer at the last tas_start() */

/* Volume limits for tas_set_volume (dB x 2, i.e. half-dB steps) */
#define TAS_VOL_MAX_HALF_DB   0      /* 0 dB digital: full scale reaches the AGAIN limit */
#define TAS_VOL_MIN_HALF_DB   (-160) /* -80 dB */

typedef struct
{
  uint8_t chan;     /* CHAN_FAULT 0x70: DC and over-current per channel */
  uint8_t global1;  /* GLOBAL_FAULT1 0x71: clock, PVDD UV/OV, ... */
  uint8_t global2;  /* GLOBAL_FAULT2 0x72: cycle-by-cycle, over-temperature */
  uint8_t warning;  /* WARNING 0x73: over-temperature levels, CBC warnings */
} tas_faults_t;

/* Start-up: call with the I2S clocks already running (datasheet 9.5.3.1). Releases PDN,
   enables the DSP in Hi-Z, waits 5 ms, applies the settings and goes to Play (muted). */
HAL_StatusTypeDef tas_start(uint32_t sample_rate);
/* Shutdown (9.5.3.2): Hi-Z, wait 6 ms, PDN low. Safe to call at any time. */
void              tas_shutdown(void);
/* Pins only, for when the extension 3V3 has gone (no I2C possible) */
void              tas_pdn_low(void);
bool              tas_is_running(void);

/* For a sample-rate change: Hi-Z before the I2S clocks change, then back to Play */
HAL_StatusTypeDef tas_hiz(void);
HAL_StatusTypeDef tas_play(uint32_t sample_rate);

HAL_StatusTypeDef tas_mute(bool mute);                 /* soft mute with volume ramp */
HAL_StatusTypeDef tas_set_volume(int16_t half_db);     /* clamped to the limits above */
int16_t           tas_volume(void);

HAL_StatusTypeDef tas_read_faults(tas_faults_t *f);
HAL_StatusTypeDef tas_clear_faults(void);
HAL_StatusTypeDef tas_read_power_state(uint8_t *state);  /* 0 deep sleep, 1 sleep, 2 Hi-Z, 3 play */

#endif /* TAS5825P_H */
