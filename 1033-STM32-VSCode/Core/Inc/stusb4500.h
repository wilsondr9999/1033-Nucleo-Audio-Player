/**
 * @file    stusb4500.h
 * @brief   Minimal STUSB4500 USB PD sink controller driver (I2C register access).
 *
 * Register addresses and sequences are from ST UM2650 Rev 2 ("STUSB4500 software
 * programming guide") and ST's STSW-STUSB003 driver (github.com/usb-c/STUSB4500,
 * USB_PD_defines_STUSB-GEN1S.h). Only the working (volatile) registers are used;
 * the NVM is never written.
 */
#ifndef STUSB4500_H
#define STUSB4500_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32g4xx_hal.h"

/* 7-bit address 0x28: ADDR0 and ADDR1 are tied to GND on the extension board. */
#define STUSB_I2C_ADDR_7BIT       0x28u

/* Registers (UM2650 Table 4) */
#define STUSB_REG_ALERT_STATUS_1  0x0Bu
#define STUSB_REG_ALERT_MASK      0x0Cu
#define STUSB_REG_PORT_STATUS_1   0x0Eu  /* bit 0: ATTACHED */
#define STUSB_REG_CMD_CTRL        0x1Au  /* PD_COMMAND_CTRL */
#define STUSB_REG_PE_FSM          0x29u
#define STUSB_REG_DEVICE_ID       0x2Fu
#define STUSB_REG_TX_HEADER_LOW   0x51u
#define STUSB_REG_DPM_PDO_NUMB    0x70u
#define STUSB_REG_DPM_SNK_PDO1    0x85u  /* PDO1 0x85, PDO2 0x89, PDO3 0x8D (4 bytes each, LSB first) */
#define STUSB_REG_RDO_STATUS      0x91u  /* 4 bytes, LSB first */

/* Number of status/transition registers cleared from ALERT_STATUS_1 (0x0B..0x17), as ST's usb_pd_init does */
#define STUSB_ALERT_CLEAR_COUNT   13u

#define STUSB_DEVICE_ID_A         0x25u
#define STUSB_DEVICE_ID_B         0x21u

/* ALERT_STATUS_1 / mask bits (a 1 in the mask register masks the alert) */
#define STUSB_AL_PRT_STATUS       (1u << 1)
#define STUSB_AL_PD_TYPEC_STATUS  (1u << 3)
#define STUSB_AL_CC_DETECTION     (1u << 6)
#define STUSB_AL_HARD_RESET       (1u << 7)

/* PD commands (UM2650 section 1.3) */
#define STUSB_TX_HEADER_SOFT_RESET 0x0Du
#define STUSB_CMD_SEND_COMMAND     0x26u

/* PE_FSM states (UM2650 section 3.25) */
#define STUSB_PE_SNK_READY        0x18u

/* Fixed-supply PDO / RDO fields (UM2650 Tables 2 and 3) */
#define STUSB_PDO_CURRENT_10MA(p) ((uint32_t)(p) & 0x3FFu)
#define STUSB_PDO_VOLTAGE_50MV(p) (((uint32_t)(p) >> 10) & 0x3FFu)
#define STUSB_PDO_FIXED(mV, mA)   ((((uint32_t)(mV) / 50u) << 10) | ((uint32_t)(mA) / 10u))

#define STUSB_RDO_MAX_CURRENT_10MA(r) ((uint32_t)(r) & 0x3FFu)
#define STUSB_RDO_OP_CURRENT_10MA(r)  (((uint32_t)(r) >> 10) & 0x3FFu)
#define STUSB_RDO_CAP_MISMATCH(r)     ((((uint32_t)(r) >> 26) & 1u) != 0u)
#define STUSB_RDO_OBJECT_POS(r)       (((uint32_t)(r) >> 28) & 0x7u)

void              stusb_init(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef stusb_read_device_id(uint8_t *id);
HAL_StatusTypeDef stusb_clear_alerts(uint8_t *alert_status);
HAL_StatusTypeDef stusb_set_alert_mask(uint8_t mask);
HAL_StatusTypeDef stusb_is_attached(bool *attached);
HAL_StatusTypeDef stusb_read_pdo_count(uint8_t *count);
HAL_StatusTypeDef stusb_write_pdo_count(uint8_t count);
HAL_StatusTypeDef stusb_read_snk_pdo(uint8_t number, uint32_t *pdo);   /* number 1..3 */
HAL_StatusTypeDef stusb_write_snk_pdo(uint8_t number, uint32_t pdo);   /* number 1..3 */
HAL_StatusTypeDef stusb_send_soft_reset(void);
HAL_StatusTypeDef stusb_read_pe_state(uint8_t *state);
HAL_StatusTypeDef stusb_read_rdo(uint32_t *rdo);

#endif /* STUSB4500_H */
