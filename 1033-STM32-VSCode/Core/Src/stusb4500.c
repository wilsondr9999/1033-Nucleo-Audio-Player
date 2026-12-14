/**
 * @file    stusb4500.c
 * @brief   Minimal STUSB4500 driver: blocking I2C register access with short timeouts.
 */
#include "stusb4500.h"

#define STUSB_I2C_TIMEOUT_MS 10u

static I2C_HandleTypeDef *s_i2c;

static HAL_StatusTypeDef rd(uint8_t reg, uint8_t *buf, uint16_t len)
{
  return HAL_I2C_Mem_Read(s_i2c, (uint16_t)(STUSB_I2C_ADDR_7BIT << 1), reg,
                          I2C_MEMADD_SIZE_8BIT, buf, len, STUSB_I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef wr(uint8_t reg, const uint8_t *buf, uint16_t len)
{
  return HAL_I2C_Mem_Write(s_i2c, (uint16_t)(STUSB_I2C_ADDR_7BIT << 1), reg,
                           I2C_MEMADD_SIZE_8BIT, (uint8_t *)buf, len, STUSB_I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef rd32(uint8_t reg, uint32_t *value)
{
  uint8_t b[4];
  HAL_StatusTypeDef st = rd(reg, b, sizeof b);
  if (st == HAL_OK)
  {
    *value = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
  }
  return st;
}

static HAL_StatusTypeDef wr32(uint8_t reg, uint32_t value)
{
  const uint8_t b[4] = { (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24) };
  return wr(reg, b, sizeof b);
}

void stusb_init(I2C_HandleTypeDef *hi2c)
{
  s_i2c = hi2c;
}

HAL_StatusTypeDef stusb_read_device_id(uint8_t *id)
{
  return rd(STUSB_REG_DEVICE_ID, id, 1);
}

/* Reading ALERT_STATUS_1 and the transition registers after it clears them and releases ALERT#. */
HAL_StatusTypeDef stusb_clear_alerts(uint8_t *alert_status)
{
  for (uint8_t i = 0; i < STUSB_ALERT_CLEAR_COUNT; i++)
  {
    uint8_t v;
    HAL_StatusTypeDef st = rd((uint8_t)(STUSB_REG_ALERT_STATUS_1 + i), &v, 1);
    if (st != HAL_OK)
    {
      return st;
    }
    if (i == 0u && alert_status != NULL)
    {
      *alert_status = v;
    }
  }
  return HAL_OK;
}

HAL_StatusTypeDef stusb_set_alert_mask(uint8_t mask)
{
  return wr(STUSB_REG_ALERT_MASK, &mask, 1);
}

HAL_StatusTypeDef stusb_is_attached(bool *attached)
{
  uint8_t v;
  HAL_StatusTypeDef st = rd(STUSB_REG_PORT_STATUS_1, &v, 1);
  if (st == HAL_OK)
  {
    *attached = (v & 0x01u) != 0u;
  }
  return st;
}

HAL_StatusTypeDef stusb_read_pdo_count(uint8_t *count)
{
  uint8_t v;
  HAL_StatusTypeDef st = rd(STUSB_REG_DPM_PDO_NUMB, &v, 1);
  if (st == HAL_OK)
  {
    *count = v & 0x03u;
  }
  return st;
}

HAL_StatusTypeDef stusb_write_pdo_count(uint8_t count)
{
  if (count < 1u || count > 3u)
  {
    return HAL_ERROR;
  }
  return wr(STUSB_REG_DPM_PDO_NUMB, &count, 1);
}

HAL_StatusTypeDef stusb_read_snk_pdo(uint8_t number, uint32_t *pdo)
{
  if (number < 1u || number > 3u)
  {
    return HAL_ERROR;
  }
  return rd32((uint8_t)(STUSB_REG_DPM_SNK_PDO1 + 4u * (number - 1u)), pdo);
}

HAL_StatusTypeDef stusb_write_snk_pdo(uint8_t number, uint32_t pdo)
{
  if (number < 1u || number > 3u)
  {
    return HAL_ERROR;
  }
  return wr32((uint8_t)(STUSB_REG_DPM_SNK_PDO1 + 4u * (number - 1u)), pdo);
}

/* UM2650 1.3: TX_HEADER_LOW = 0x0D (Soft_Reset), then PD_COMMAND_CTRL = 0x26 (SEND_COMMAND). */
HAL_StatusTypeDef stusb_send_soft_reset(void)
{
  const uint8_t header[2] = { STUSB_TX_HEADER_SOFT_RESET, 0x00u };
  HAL_StatusTypeDef st = wr(STUSB_REG_TX_HEADER_LOW, header, sizeof header);
  if (st != HAL_OK)
  {
    return st;
  }
  const uint8_t cmd = STUSB_CMD_SEND_COMMAND;
  return wr(STUSB_REG_CMD_CTRL, &cmd, 1);
}

HAL_StatusTypeDef stusb_read_pe_state(uint8_t *state)
{
  return rd(STUSB_REG_PE_FSM, state, 1);
}

HAL_StatusTypeDef stusb_read_rdo(uint32_t *rdo)
{
  return rd32(STUSB_REG_RDO_STATUS, rdo);
}
