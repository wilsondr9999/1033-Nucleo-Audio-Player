/**
 * @file    sd_spi.h
 * @brief   microSD card in SPI mode on SPI3 (SD_SCK PC10, SD_MISO PC11, SD_MOSI PC12,
 *          SD_CS PD2, card detect SD_CardDet PC7: high = card inserted).
 *
 * Follows the SD Physical Layer Simplified Specification, SPI mode: CMD0, CMD8, ACMD41
 * with HCS, CMD58 for the addressing mode, CMD16 for standard-capacity cards. Start-up at
 * 85 MHz / 256 = 332 kHz (the spec's limit is 400 kHz), data at 85 MHz / 4 = 21.25 MHz
 * (limit 25 MHz). Blocks are 512 bytes. Transfers are blocking.
 */
#ifndef SD_SPI_H
#define SD_SPI_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  SD_OK = 0,
  SD_ERR_NO_CARD,
  SD_ERR_NO_POWER,     /* extension 3V3 absent */
  SD_ERR_TIMEOUT,
  SD_ERR_CMD,          /* unexpected command response */
  SD_ERR_UNUSABLE,     /* card does not accept 2.7-3.6 V, or not an SD card */
  SD_ERR_DATA,         /* data token / response error */
  SD_ERR_SPI
} sd_status_t;

typedef enum
{
  SD_TYPE_NONE = 0,
  SD_TYPE_SDSC_V1,     /* standard capacity, spec 1.x: byte addressing */
  SD_TYPE_SDSC_V2,     /* standard capacity, spec 2.0+: byte addressing */
  SD_TYPE_SDHC_SDXC    /* high/extended capacity: block addressing */
} sd_type_t;

bool        sd_card_present(void);
sd_status_t sd_init(void);
sd_status_t sd_last_init_status(void);   /* result of the last sd_init (FatFs keeps only pass/fail) */
void        sd_deinit(void);            /* card removed or 3V3 gone */
bool        sd_is_ready(void);
sd_type_t   sd_type(void);
uint32_t    sd_sector_count(void);      /* 512-byte sectors, from the CSD */

sd_status_t sd_read(uint8_t *buf, uint32_t sector, uint32_t count);
sd_status_t sd_write(const uint8_t *buf, uint32_t sector, uint32_t count);
sd_status_t sd_sync(void);              /* wait until the card is not busy */

const char *sd_status_name(sd_status_t s);
const char *sd_type_name(sd_type_t t);

#endif /* SD_SPI_H */
