/**
 * @file    usbpd.h
 * @brief   USB PD start-up: ask the source for 20 V / 2.5 A through the STUSB4500 and
 *          check the contract (1033 Pin Plan, "USB PD start-up (firmware)").
 */
#ifndef USBPD_H
#define USBPD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  USBPD_RESULT_NONE = 0,     /* extension board off, or start-up not finished */
  USBPD_RESULT_OK_20V,       /* 20 V at 2.5 A contract: audio may run */
  USBPD_RESULT_INCOMPATIBLE, /* the supply does not offer 20 V at 2.5 A */
  USBPD_RESULT_ERROR         /* STUSB4500 not answering, or negotiation timed out */
} usbpd_result_t;

typedef struct
{
  uint32_t rdo;              /* RDO_REG_STATUS as last read */
  uint8_t  object_pos;       /* source PDO index requested (0 = USB-C only, no PD contract) */
  uint16_t op_current_ma;    /* requested operating current */
  uint8_t  cap_mismatch;     /* 1 = no sink PDO matched the source */
} usbpd_contract_t;

void           usbpd_start(void);      /* call when the extension 3V3 comes up */
void           usbpd_stop(void);       /* call when it goes away */
void           usbpd_poll(void);       /* call from the main loop */
void           usbpd_on_alert(void);   /* call from the PD_Alert EXTI callback */
usbpd_result_t usbpd_result(void);
bool           usbpd_no_answer(void);  /* STUSB4500 stopped answering on I2C: VBUS is gone */
const usbpd_contract_t *usbpd_contract(void);
const char    *usbpd_result_name(usbpd_result_t r);

#endif /* USBPD_H */
