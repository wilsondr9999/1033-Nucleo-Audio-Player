/**
 * @file    tas5825p.c
 * @brief   TAS5825P driver (TI SLASET9A).
 *
 * DSP configuration: TI's documented flow is to load a configuration made with TI's PPC3
 * tool (section 10.2.4) between the Hi-Z and Play steps. This driver writes only the
 * book 0 / page 0 control registers and leaves the DSP at its power-up defaults; a PPC3
 * export can be added in tas_apply_ppc3_config() if the default does not play, or for
 * speaker EQ.
 *
 * Settings chosen here (not from the datasheet; review them):
 *  - AGAIN -3.5 dB: the 0 dB setting is a 29.5 V peak output, above the 20 V PVDD, so full
 *    scale would clip. -3.5 dB gives 29.5 V x 10^(-3.5/20) = 19.7 V peak.
 *  - Start-up digital volume -20 dB, muted until playback starts.
 *  - Switching frequency, modulation and BTL mode left at their reset values
 *    (384 kHz, BD, BTL).
 */
#include "tas5825p.h"
#include "main.h"
#include <stdio.h>

extern I2C_HandleTypeDef hi2c3;

#define I2C_TIMEOUT_MS 10u

/* Book 0, page 0 registers */
#define REG_PAGE          0x00u
#define REG_DEVICE_CTRL2  0x03u   /* [4] DIS_DSP, [3] MUTE, [1:0] state */
#define REG_SIG_CH_CTRL   0x28u   /* [3:0] FS mode */
#define REG_SAP_CTRL1     0x33u   /* [5:4] format, [1:0] word length */
#define REG_DIG_VOL       0x4Cu   /* 0x30 = 0 dB, 0.5 dB per step, 0xFF mute */
#define REG_AGAIN         0x54u   /* [4:0] 0 = 0 dB (29.5 V peak), -0.5 dB per step */
#define REG_GPIO_CTRL     0x60u   /* [0] GPIO0 output enable */
#define REG_GPIO0_SEL     0x61u   /* 1011 = FAULTZ */
#define REG_DIE_ID        0x67u
#define REG_POWER_STATE   0x68u
#define REG_CHAN_FAULT    0x70u
#define REG_FAULT_CLEAR   0x78u   /* [7] analog fault clear */
#define REG_BOOK          0x7Fu

#define DIE_ID_TAS5825P   0x97u
#define TAS_PDN_WAKE_MS   100u    /* PDN high to first I2C answer, at most */

static uint32_t s_wake_ms;

uint32_t tas_wake_ms(void)
{
  return s_wake_ms;
}

#define CTRL2_DIS_DSP     (1u << 4)
#define CTRL2_MUTE        (1u << 3)
#define STATE_HIZ         0x02u
#define STATE_PLAY        0x03u

#define SAP_I2S_24BIT     0x02u   /* I2S format; 16-bit data in 32-bit slots reads correctly */
#define GPIO0_SEL_FAULTZ  0x0Bu
#define AGAIN_SETTING     7u      /* 7 x -0.5 dB = -3.5 dB */
#define VOL_DEFAULT_HALF_DB (-40) /* -20 dB */

static bool    s_running;
static bool    s_muted = true;
static int16_t s_vol_half_db = VOL_DEFAULT_HALF_DB;

static HAL_StatusTypeDef wr(uint8_t reg, uint8_t val)
{
  return HAL_I2C_Mem_Write(&hi2c3, (uint16_t)(TAS_I2C_ADDR_7BIT << 1), reg, I2C_MEMADD_SIZE_8BIT,
                           &val, 1, I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef rd(uint8_t reg, uint8_t *val, uint16_t n)
{
  return HAL_I2C_Mem_Read(&hi2c3, (uint16_t)(TAS_I2C_ADDR_7BIT << 1), reg, I2C_MEMADD_SIZE_8BIT,
                          val, n, I2C_TIMEOUT_MS);
}

static uint8_t fs_mode(uint32_t rate)
{
  /* SIG_CH_CTRL FSMODE: must be set by hand for the 44.1 kHz family */
  switch (rate)
  {
    case 32000u: return 0x06u;
    case 44100u: return 0x08u;
    case 48000u: return 0x09u;
    case 88200u: return 0x0Au;
    case 96000u: return 0x0Bu;
    default:     return 0x00u;   /* auto detection */
  }
}

static uint8_t ctrl2(uint8_t state)
{
  return (uint8_t)(state | (s_muted ? CTRL2_MUTE : 0u));   /* DIS_DSP = 0 */
}

static uint8_t vol_reg(int16_t half_db)
{
  return (uint8_t)(0x30 - half_db);   /* 0x30 = 0 dB, +1 = -0.5 dB */
}

/* Hook for a TI PPC3 export (register/value list for books other than 0). Empty for now. */
static HAL_StatusTypeDef tas_apply_ppc3_config(void)
{
  return HAL_OK;
}

void tas_pdn_low(void)
{
  HAL_GPIO_WritePin(Aud_PDN_GPIO_Port, Aud_PDN_Pin, GPIO_PIN_RESET);
  s_running = false;
}

bool tas_is_running(void)
{
  return s_running;
}

HAL_StatusTypeDef tas_start(uint32_t sample_rate)
{
  HAL_StatusTypeDef st = HAL_ERROR;
  uint8_t id = 0;

  HAL_GPIO_WritePin(Aud_PDN_GPIO_Port, Aud_PDN_Pin, GPIO_PIN_SET);

  /* I2C answers only once PDN is high (SLASET9A gives no time). On the first board it ACKs at
     once but DIE_ID reads 0x00 until the device has initialised (bring-up 2026-12-28), so wait
     for the right ID, up to TAS_PDN_WAKE_MS, and log the time it took. */
  const uint32_t t0 = HAL_GetTick();
  while (HAL_GetTick() - t0 < TAS_PDN_WAKE_MS)
  {
    st = rd(REG_DIE_ID, &id, 1);
    if (st == HAL_OK && id == DIE_ID_TAS5825P)
    {
      break;
    }
  }
  s_wake_ms = HAL_GetTick() - t0;
  if (st != HAL_OK || id != DIE_ID_TAS5825P)
  {
    printf("[amp] TAS5825P DIE_ID: %s after %lu ms, id 0x%02X (expected 0x97)\r\n", st == HAL_OK ? "read" : "no answer",
           (unsigned long)s_wake_ms, id);
    tas_pdn_low();
    return HAL_ERROR;
  }

  s_muted = true;
  if (wr(REG_PAGE, 0x00u) != HAL_OK || wr(REG_BOOK, 0x00u) != HAL_OK || wr(REG_PAGE, 0x00u) != HAL_OK ||
      wr(REG_DEVICE_CTRL2, ctrl2(STATE_HIZ)) != HAL_OK)   /* Hi-Z, DSP enabled */
  {
    printf("[amp] TAS5825P page/book/Hi-Z write failed (I2C error 0x%08lX)\r\n", (unsigned long)HAL_I2C_GetError(&hi2c3));
    tas_pdn_low();
    return HAL_ERROR;
  }
  HAL_Delay(5);                                           /* at least 5 ms (9.5.3.1 step 5) */

  int step = 0;
  st = tas_apply_ppc3_config();
  if (st == HAL_OK) { step = 1; st = wr(REG_PAGE, 0x00u); }
  if (st == HAL_OK) { step = 2; st = wr(REG_BOOK, 0x00u); }
  if (st == HAL_OK) { step = 3; st = wr(REG_PAGE, 0x00u); }
  if (st == HAL_OK) { step = 4; st = wr(REG_SAP_CTRL1, SAP_I2S_24BIT); }
  if (st == HAL_OK) { step = 5; st = wr(REG_SIG_CH_CTRL, fs_mode(sample_rate)); }
  if (st == HAL_OK) { step = 6; st = wr(REG_AGAIN, AGAIN_SETTING); }
  if (st == HAL_OK) { step = 7; st = wr(REG_DIG_VOL, vol_reg(s_vol_half_db)); }
  if (st == HAL_OK) { step = 8; st = wr(REG_GPIO0_SEL, GPIO0_SEL_FAULTZ); }
  if (st == HAL_OK) { step = 9; st = wr(REG_GPIO_CTRL, 0x01u); }        /* GPIO0 output (FAULTZ) */
  if (st == HAL_OK) { step = 10; st = wr(REG_FAULT_CLEAR, 0x80u); }
  if (st == HAL_OK) { step = 11; st = wr(REG_DEVICE_CTRL2, ctrl2(STATE_PLAY)); }
  if (st != HAL_OK)
  {
    printf("[amp] TAS5825P start sequence failed at step %d (0 = PPC3 config), I2C error 0x%08lX\r\n",
           step, (unsigned long)HAL_I2C_GetError(&hi2c3));
    tas_pdn_low();
    return st;
  }
  s_running = true;
  return HAL_OK;
}

void tas_shutdown(void)
{
  if (s_running)
  {
    s_muted = true;
    (void)wr(REG_DEVICE_CTRL2, ctrl2(STATE_HIZ));
    HAL_Delay(6);                                         /* at least 6 ms (9.5.3.2 step 3) */
  }
  tas_pdn_low();
}

HAL_StatusTypeDef tas_hiz(void)
{
  return wr(REG_DEVICE_CTRL2, ctrl2(STATE_HIZ));
}

HAL_StatusTypeDef tas_play(uint32_t sample_rate)
{
  HAL_StatusTypeDef st = wr(REG_SIG_CH_CTRL, fs_mode(sample_rate));
  if (st == HAL_OK)
  {
    st = wr(REG_DEVICE_CTRL2, ctrl2(STATE_PLAY));
  }
  return st;
}

HAL_StatusTypeDef tas_mute(bool mute)
{
  s_muted = mute;
  return s_running ? wr(REG_DEVICE_CTRL2, ctrl2(STATE_PLAY)) : HAL_OK;
}

HAL_StatusTypeDef tas_set_volume(int16_t half_db)
{
  if (half_db > TAS_VOL_MAX_HALF_DB)
  {
    half_db = TAS_VOL_MAX_HALF_DB;
  }
  if (half_db < TAS_VOL_MIN_HALF_DB)
  {
    half_db = TAS_VOL_MIN_HALF_DB;
  }
  s_vol_half_db = half_db;
  return s_running ? wr(REG_DIG_VOL, vol_reg(half_db)) : HAL_OK;
}

int16_t tas_volume(void)
{
  return s_vol_half_db;
}

HAL_StatusTypeDef tas_read_faults(tas_faults_t *f)
{
  uint8_t b[4];
  HAL_StatusTypeDef st = rd(REG_CHAN_FAULT, b, 4);   /* 0x70..0x73 */
  if (st == HAL_OK)
  {
    f->chan = b[0];
    f->global1 = b[1];
    f->global2 = b[2];
    f->warning = b[3];
  }
  return st;
}

HAL_StatusTypeDef tas_clear_faults(void)
{
  return wr(REG_FAULT_CLEAR, 0x80u);
}

HAL_StatusTypeDef tas_read_power_state(uint8_t *state)
{
  return rd(REG_POWER_STATE, state, 1);
}
