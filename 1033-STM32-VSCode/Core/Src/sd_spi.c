/**
 * @file    sd_spi.c
 * @brief   microSD card in SPI mode on SPI3 (see sd_spi.h).
 */
#include "sd_spi.h"
#include <string.h>
#include "main.h"
#include "ext_power.h"

extern SPI_HandleTypeDef hspi3;

#define SD_BLOCK            512u
#define SD_SPI_TIMEOUT_MS   20u
#define SD_INIT_TIMEOUT_MS  1000u   /* ACMD41: the spec allows up to 1 s */
#define SD_READ_TIMEOUT_MS  200u    /* data token after a read command */
#define SD_BUSY_TIMEOUT_MS  500u    /* write / erase busy */

#define SPI_SLOW SPI_BAUDRATEPRESCALER_256   /* 85 MHz / 256 = 332 kHz */
#define SPI_FAST SPI_BAUDRATEPRESCALER_4     /* 85 MHz / 4 = 21.25 MHz */

/* Commands */
#define CMD0   0u    /* GO_IDLE_STATE */
#define CMD8   8u    /* SEND_IF_COND */
#define CMD9   9u    /* SEND_CSD */
#define CMD12  12u   /* STOP_TRANSMISSION */
#define CMD16  16u   /* SET_BLOCKLEN */
#define CMD17  17u   /* READ_SINGLE_BLOCK */
#define CMD18  18u   /* READ_MULTIPLE_BLOCK */
#define CMD24  24u   /* WRITE_BLOCK */
#define CMD25  25u   /* WRITE_MULTIPLE_BLOCK */
#define CMD55  55u   /* APP_CMD */
#define CMD58  58u   /* READ_OCR */
#define ACMD41 41u   /* SD_SEND_OP_COND (after CMD55) */

#define R1_IDLE        0x01u
#define R1_ILLEGAL_CMD 0x04u

#define TOKEN_START_BLOCK    0xFEu   /* single read / write, and multiple read */
#define TOKEN_START_MULTI_WR 0xFCu
#define TOKEN_STOP_MULTI_WR  0xFDu

static sd_type_t s_type;
static bool      s_ready;
static uint32_t  s_sectors;

/* Transmitted while receiving: MOSI must stay high during reads */
static const uint8_t s_ff[SD_BLOCK] = { [0 ... SD_BLOCK - 1u] = 0xFFu };

/* ---------- low level ---------- */

static bool powered(void)
{
  return ext_power_sense_high();
}

static void spi_speed(uint32_t prescaler)
{
  __HAL_SPI_DISABLE(&hspi3);
  MODIFY_REG(hspi3.Instance->CR1, SPI_CR1_BR, prescaler);
  hspi3.Init.BaudRatePrescaler = prescaler;
}

static bool xfer(const uint8_t *tx, uint8_t *rx, uint16_t len)
{
  if (!powered())
  {
    return false;
  }
  return HAL_SPI_TransmitReceive(&hspi3, (uint8_t *)tx, rx, len, SD_SPI_TIMEOUT_MS) == HAL_OK;
}

static uint8_t rx_byte(void)
{
  uint8_t r = 0xFFu;
  (void)xfer(s_ff, &r, 1);
  return r;
}

static bool tx_bytes(const uint8_t *buf, uint16_t len)
{
  /* Received bytes are discarded; the SPI is full duplex. */
  static uint8_t sink[SD_BLOCK];
  return xfer(buf, sink, len);
}

static bool rx_bytes(uint8_t *buf, uint16_t len)
{
  return xfer(s_ff, buf, len);
}

static void cs_low(void)
{
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_RESET);
}

/* Release the card: CS high, then 8 more clocks so it lets go of MISO. */
static void deselect(void)
{
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
  (void)rx_byte();
}

static bool wait_ready(uint32_t timeout_ms)
{
  const uint32_t t0 = HAL_GetTick();
  do
  {
    if (rx_byte() == 0xFFu)
    {
      return true;
    }
  } while (powered() && HAL_GetTick() - t0 < timeout_ms);
  return false;
}

static bool select_card(void)
{
  cs_low();
  (void)rx_byte();
  if (wait_ready(SD_BUSY_TIMEOUT_MS))
  {
    return true;
  }
  deselect();
  return false;
}

/* Send a command and return its R1 (0xFF on timeout). The card is left selected. */
static uint8_t send_cmd(uint8_t cmd, uint32_t arg)
{
  if (cmd == ACMD41)
  {
    uint8_t r1 = send_cmd(CMD55, 0);
    if (r1 > R1_IDLE)
    {
      return r1;
    }
  }

  if (cmd != CMD12)
  {
    deselect();
    if (!select_card())
    {
      return 0xFFu;
    }
  }

  uint8_t crc = 0x01u;               /* CRC is only checked for CMD0 and CMD8 in SPI mode */
  if (cmd == CMD0)
  {
    crc = 0x95u;
  }
  else if (cmd == CMD8)
  {
    crc = 0x87u;
  }
  const uint8_t frame[6] = { (uint8_t)(0x40u | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
                             (uint8_t)(arg >> 8), (uint8_t)arg, crc };
  if (!tx_bytes(frame, sizeof frame))
  {
    return 0xFFu;
  }
  if (cmd == CMD12)
  {
    (void)rx_byte();                 /* stuff byte */
  }

  uint8_t r1 = 0xFFu;
  for (uint8_t n = 0; n < 10u; n++)
  {
    r1 = rx_byte();
    if ((r1 & 0x80u) == 0u)
    {
      break;
    }
  }
  return r1;
}

static bool rx_datablock(uint8_t *buf, uint16_t len)
{
  const uint32_t t0 = HAL_GetTick();
  uint8_t token;
  do
  {
    token = rx_byte();
  } while (token == 0xFFu && powered() && HAL_GetTick() - t0 < SD_READ_TIMEOUT_MS);
  if (token != TOKEN_START_BLOCK)
  {
    return false;
  }
  uint8_t crc[2];
  return rx_bytes(buf, len) && rx_bytes(crc, 2);
}

/* token TOKEN_START_BLOCK / TOKEN_START_MULTI_WR with 512 bytes, or TOKEN_STOP_MULTI_WR alone */
static bool tx_datablock(const uint8_t *buf, uint8_t token)
{
  if (!wait_ready(SD_BUSY_TIMEOUT_MS) || !tx_bytes(&token, 1))
  {
    return false;
  }
  if (token == TOKEN_STOP_MULTI_WR)
  {
    return true;
  }
  static const uint8_t crc[2] = { 0xFFu, 0xFFu };
  if (!tx_bytes(buf, SD_BLOCK) || !tx_bytes(crc, 2))
  {
    return false;
  }
  return (rx_byte() & 0x1Fu) == 0x05u;   /* data response: accepted */
}

/* ---------- capacity from the CSD ---------- */

static uint32_t csd_sectors(const uint8_t *csd)
{
  if ((csd[0] >> 6) == 1u)
  {
    /* CSD version 2.0 (SDHC/SDXC): capacity = (C_SIZE + 1) * 512 KiB */
    const uint32_t c_size = ((uint32_t)(csd[7] & 0x3Fu) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
    return (c_size + 1u) << 10;
  }
  /* CSD version 1.0: capacity = (C_SIZE + 1) * 2^(C_SIZE_MULT + 2) * 2^READ_BL_LEN */
  const uint32_t read_bl_len = csd[5] & 0x0Fu;
  const uint32_t c_size = ((uint32_t)(csd[6] & 0x03u) << 10) | ((uint32_t)csd[7] << 2) | ((uint32_t)csd[8] >> 6);
  const uint32_t c_size_mult = ((uint32_t)(csd[9] & 0x03u) << 1) | ((uint32_t)csd[10] >> 7);
  return (c_size + 1u) << (c_size_mult + 2u + read_bl_len - 9u);
}

/* ---------- public ---------- */

bool sd_card_present(void)
{
  return HAL_GPIO_ReadPin(SD_CardDet_GPIO_Port, SD_CardDet_Pin) == GPIO_PIN_SET;
}

bool sd_is_ready(void)
{
  return s_ready && powered() && sd_card_present();
}

sd_type_t sd_type(void)
{
  return s_type;
}

uint32_t sd_sector_count(void)
{
  return s_sectors;
}

void sd_deinit(void)
{
  s_ready = false;
  s_type = SD_TYPE_NONE;
  s_sectors = 0;
}

static sd_status_t init_card(void)
{
  uint8_t r7[4];
  uint8_t csd[16];

  sd_deinit();
  if (!powered())
  {
    return SD_ERR_NO_POWER;
  }
  if (!sd_card_present())
  {
    return SD_ERR_NO_CARD;
  }

  /* At least 74 clocks with CS high (and MOSI high) to enter native mode, then SPI mode */
  spi_speed(SPI_SLOW);
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
  if (!rx_bytes(r7, 4) || !rx_bytes(r7, 4) || !rx_bytes(r7, 2))
  {
    return SD_ERR_SPI;
  }

  uint8_t r1 = 0xFFu;
  for (uint8_t tries = 0; tries < 5u && r1 != R1_IDLE; tries++)
  {
    r1 = send_cmd(CMD0, 0);
  }
  if (r1 != R1_IDLE)
  {
    deselect();
    return powered() ? SD_ERR_TIMEOUT : SD_ERR_NO_POWER;
  }

  sd_type_t type;
  uint32_t acmd41_arg;
  r1 = send_cmd(CMD8, 0x000001AAu);            /* 2.7-3.6 V, check pattern 0xAA */
  if (r1 == R1_IDLE)
  {
    if (!rx_bytes(r7, 4))
    {
      deselect();
      return SD_ERR_SPI;
    }
    if (r7[2] != 0x01u || r7[3] != 0xAAu)
    {
      deselect();
      return SD_ERR_UNUSABLE;
    }
    type = SD_TYPE_SDSC_V2;
    acmd41_arg = 1u << 30;                     /* HCS: host supports high capacity */
  }
  else if (r1 & R1_ILLEGAL_CMD)
  {
    type = SD_TYPE_SDSC_V1;
    acmd41_arg = 0u;
  }
  else
  {
    deselect();
    return SD_ERR_CMD;
  }

  const uint32_t t0 = HAL_GetTick();
  do
  {
    r1 = send_cmd(ACMD41, acmd41_arg);
  } while (r1 == R1_IDLE && powered() && HAL_GetTick() - t0 < SD_INIT_TIMEOUT_MS);
  if (r1 != 0u)
  {
    deselect();
    return (r1 == R1_IDLE) ? SD_ERR_TIMEOUT : SD_ERR_UNUSABLE;
  }

  if (type == SD_TYPE_SDSC_V2)
  {
    if (send_cmd(CMD58, 0) != 0u || !rx_bytes(r7, 4))
    {
      deselect();
      return SD_ERR_CMD;
    }
    if (r7[0] & 0x40u)                         /* OCR bit 30, CCS */
    {
      type = SD_TYPE_SDHC_SDXC;
    }
  }
  if (type != SD_TYPE_SDHC_SDXC && send_cmd(CMD16, SD_BLOCK) != 0u)
  {
    deselect();
    return SD_ERR_CMD;
  }

  spi_speed(SPI_FAST);
  if (send_cmd(CMD9, 0) != 0u || !rx_datablock(csd, sizeof csd))
  {
    deselect();
    return SD_ERR_DATA;
  }
  deselect();

  s_type = type;
  s_sectors = csd_sectors(csd);
  s_ready = true;
  return SD_OK;
}

sd_status_t sd_read(uint8_t *buf, uint32_t sector, uint32_t count)
{
  if (!sd_is_ready())
  {
    return powered() ? SD_ERR_NO_CARD : SD_ERR_NO_POWER;
  }
  if (count == 0u)
  {
    return SD_OK;
  }
  const uint32_t addr = (s_type == SD_TYPE_SDHC_SDXC) ? sector : sector * SD_BLOCK;
  sd_status_t st = SD_OK;

  if (count == 1u)
  {
    if (send_cmd(CMD17, addr) != 0u || !rx_datablock(buf, SD_BLOCK))
    {
      st = SD_ERR_DATA;
    }
  }
  else
  {
    if (send_cmd(CMD18, addr) != 0u)
    {
      st = SD_ERR_CMD;
    }
    while (st == SD_OK && count > 0u)
    {
      if (!rx_datablock(buf, SD_BLOCK))
      {
        st = SD_ERR_DATA;
      }
      buf += SD_BLOCK;
      count--;
    }
    (void)send_cmd(CMD12, 0);
  }
  deselect();
  return st;
}

sd_status_t sd_write(const uint8_t *buf, uint32_t sector, uint32_t count)
{
  if (!sd_is_ready())
  {
    return powered() ? SD_ERR_NO_CARD : SD_ERR_NO_POWER;
  }
  if (count == 0u)
  {
    return SD_OK;
  }
  const uint32_t addr = (s_type == SD_TYPE_SDHC_SDXC) ? sector : sector * SD_BLOCK;
  sd_status_t st = SD_OK;

  if (count == 1u)
  {
    if (send_cmd(CMD24, addr) != 0u || !tx_datablock(buf, TOKEN_START_BLOCK))
    {
      st = SD_ERR_DATA;
    }
  }
  else
  {
    if (send_cmd(CMD25, addr) != 0u)
    {
      st = SD_ERR_CMD;
    }
    while (st == SD_OK && count > 0u)
    {
      if (!tx_datablock(buf, TOKEN_START_MULTI_WR))
      {
        st = SD_ERR_DATA;
      }
      buf += SD_BLOCK;
      count--;
    }
    if (!tx_datablock(NULL, TOKEN_STOP_MULTI_WR) && st == SD_OK)
    {
      st = SD_ERR_DATA;
    }
  }
  /* Wait for the programming to finish before releasing the card */
  if (!wait_ready(SD_BUSY_TIMEOUT_MS) && st == SD_OK)
  {
    st = SD_ERR_TIMEOUT;
  }
  deselect();
  return st;
}

sd_status_t sd_sync(void)
{
  if (!sd_is_ready())
  {
    return powered() ? SD_ERR_NO_CARD : SD_ERR_NO_POWER;
  }
  cs_low();
  const bool ok = wait_ready(SD_BUSY_TIMEOUT_MS);
  deselect();
  return ok ? SD_OK : SD_ERR_TIMEOUT;
}

const char *sd_status_name(sd_status_t s)
{
  switch (s)
  {
    case SD_OK:           return "OK";
    case SD_ERR_NO_CARD:  return "no card";
    case SD_ERR_NO_POWER: return "no 3V3";
    case SD_ERR_TIMEOUT:  return "timeout";
    case SD_ERR_CMD:      return "command error";
    case SD_ERR_UNUSABLE: return "unusable card";
    case SD_ERR_DATA:     return "data error";
    default:              return "SPI error";
  }
}

const char *sd_type_name(sd_type_t t)
{
  switch (t)
  {
    case SD_TYPE_SDSC_V1:   return "SDSC (v1)";
    case SD_TYPE_SDSC_V2:   return "SDSC (v2)";
    case SD_TYPE_SDHC_SDXC: return "SDHC/SDXC";
    default:                return "none";
  }
}

static sd_status_t s_last_init = SD_OK;

/* sd_init is called by FatFs (disk_initialize), which keeps only pass/fail: the reason is kept
   here for the log. */
sd_status_t sd_init(void)
{
  s_last_init = init_card();
  return s_last_init;
}

sd_status_t sd_last_init_status(void)
{
  return s_last_init;
}
