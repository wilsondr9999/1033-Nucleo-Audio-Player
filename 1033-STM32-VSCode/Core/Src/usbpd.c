/**
 * @file    usbpd.c
 * @brief   USB PD start-up sequence (non-blocking, polled from the main loop).
 *
 * On every extension power-up:
 *  1. Wait until the STUSB4500 answers on I2C3 (device ID 0x25 or 0x21).
 *  1a. Let its own start-up negotiation finish: wait for PE_SNK_READY, up to
 *     USBPD_SETTLE_MS. If there is still no contract then (RDO 0), the source is USB-C
 *     without PD (5 V only): report incompatible, without PDO writes or Soft_Reset.
 *  2. Write sink PDO2 and PDO3 = 20 V / 2.5 A into its working registers (NVM untouched)
 *     and set 3 active PDOs. PDO1 stays 5 V, as USB PD requires.
 *  3. Send a Soft_Reset message, so the source re-sends its capabilities and the
 *     STUSB4500 negotiates again with the new PDOs (UM2650 sections 1.3 and 1.5).
 *  4. Wait for the policy engine to reach PE_SNK_READY (PE_FSM register), with a timeout.
 *  5. Read the RDO and decide.
 *
 * Contract check: the RDO gives the source PDO position, the requested current and the
 * capability-mismatch flag, but not the voltage. The source's PDO1 is always the 5 V
 * fixed supply (USB PD rule), and our only sink PDOs above 5 V are PDO2 and PDO3, both
 * 20 V / 2.5 A. So "object position >= 2, no capability mismatch, 2.5 A requested"
 * means a 20 V / 2.5 A contract. Anything else is reported as incompatible.
 *
 * If the extension power drops during a renegotiation (a source answering with a Hard
 * Reset removes VBUS), the attempt counter is kept; after USBPD_MAX_ATTEMPTS the
 * firmware stops renegotiating and only reports the contract it finds.
 */
#include "usbpd.h"
#include <stdbool.h>
#include <stdio.h>
#include "main.h"
#include "stusb4500.h"

#define USBPD_TARGET_MV            20000u
#define USBPD_TARGET_MA            2500u
#define USBPD_PROBE_INTERVAL_MS    20u
#define USBPD_PROBE_TIMEOUT_MS     500u
#define USBPD_SETTLE_MS            1500u  /* STUSB4500 found to its own start-up contract (bring-up 2026-12-28) */
#define USBPD_LEAVE_READY_MS       100u   /* time allowed for PE_FSM to leave SNK_READY after the soft reset */
#define USBPD_NEGOTIATION_MS       2000u  /* soft reset to SNK_READY */
#define USBPD_POLL_INTERVAL_MS     10u
#define USBPD_MAX_ATTEMPTS         3u
#define USBPD_I2C_RETRY_MS         100u   /* PE_FSM reads may fail this long before it is an error: on unplug the
                                             STUSB4500 (VBUS-powered) stops answering before the 50 ms 3V3
                                             debounce reports the extension off (bring-up 2026-12-28) */

/* Alerts left unmasked: the same set as ST's usb_pd_init */
#define USBPD_ALERT_MASK (uint8_t)(0xFFu & ~(STUSB_AL_PRT_STATUS | STUSB_AL_PD_TYPEC_STATUS | \
                                             STUSB_AL_CC_DETECTION | STUSB_AL_HARD_RESET))

extern I2C_HandleTypeDef hi2c3;

typedef enum
{
  ST_IDLE = 0,
  ST_PROBE,
  ST_WAIT_SETTLE,
  ST_WAIT_LEAVE_READY,
  ST_WAIT_READY,
  ST_DONE
} state_t;

static state_t          s_state;
static usbpd_result_t   s_result;
static usbpd_contract_t s_contract;
static uint32_t         s_t0;         /* start of the current state */
static uint32_t         s_last_poll;
static uint8_t          s_ready_count;
static uint8_t          s_attempts;   /* kept across power cycles, cleared on success */
static volatile bool    s_alert_flag;
static bool             s_i2c_failing;
static bool             s_renegotiating; /* Soft_Reset sent, contract not settled yet */
static bool             s_no_answer;     /* the STUSB4500 stopped answering on I2C (VBUS gone) */
static uint32_t         s_i2c_fail_t0;

static const uint32_t TARGET_PDO = STUSB_PDO_FIXED(USBPD_TARGET_MV, USBPD_TARGET_MA);

static bool contract_ok(const usbpd_contract_t *c)
{
  return c->object_pos >= 2u && !c->cap_mismatch && c->op_current_ma == USBPD_TARGET_MA;
}

static void print_pdo(const char *name, uint32_t pdo)
{
  printf("[pd]   %s %lu mV %lu mA (0x%08lX)\r\n", name,
         (unsigned long)(STUSB_PDO_VOLTAGE_50MV(pdo) * 50u),
         (unsigned long)(STUSB_PDO_CURRENT_10MA(pdo) * 10u), (unsigned long)pdo);
}

static void print_contract(const char *when)
{
  printf("[pd] %s: RDO 0x%08lX, source PDO %u, %u mA, mismatch %u\r\n", when,
         (unsigned long)s_contract.rdo, s_contract.object_pos, s_contract.op_current_ma,
         s_contract.cap_mismatch);
}

static void finish(usbpd_result_t r)
{
  s_result = r;
  s_state = (r == USBPD_RESULT_ERROR) ? ST_IDLE : ST_DONE;
  s_renegotiating = false;
  if (r == USBPD_RESULT_OK_20V)
  {
    s_attempts = 0;
  }
  printf("[pd] result: %s\r\n", usbpd_result_name(r));
}

static void fail(const char *what)
{
  printf("[pd] error: %s\r\n", what);
  finish(USBPD_RESULT_ERROR);
}

/* The STUSB4500 is powered from VBUS only: no I2C answer means VBUS is gone, even if the
   3V3 sense still reads high (back-powering through the I/O lines, bring-up 2026-12-28) */
static void fail_no_answer(const char *what)
{
  s_no_answer = true;
  fail(what);
}

static bool read_contract(void)
{
  uint32_t rdo;
  if (stusb_read_rdo(&rdo) != HAL_OK)
  {
    return false;
  }
  s_contract.rdo = rdo;
  s_contract.object_pos = (uint8_t)STUSB_RDO_OBJECT_POS(rdo);
  s_contract.op_current_ma = (uint16_t)(STUSB_RDO_OP_CURRENT_10MA(rdo) * 10u);
  s_contract.cap_mismatch = STUSB_RDO_CAP_MISMATCH(rdo) ? 1u : 0u;
  return true;
}

static void evaluate(const char *when)
{
  if (!read_contract())
  {
    fail_no_answer("RDO read");
    return;
  }
  print_contract(when);
  finish(contract_ok(&s_contract) ? USBPD_RESULT_OK_20V : USBPD_RESULT_INCOMPATIBLE);
}

static void service_alert(void)
{
  if (!s_alert_flag && HAL_GPIO_ReadPin(PD_Alert_GPIO_Port, PD_Alert_Pin) != GPIO_PIN_RESET)
  {
    return;
  }
  s_alert_flag = false;
  uint8_t status = 0;
  if (stusb_clear_alerts(&status) == HAL_OK && s_state == ST_DONE)
  {
    /* Something changed after the contract was settled (new negotiation, hard reset,
       detach): wait for the policy engine to settle and check the contract again. */
    printf("[pd] alert 0x%02X: re-checking contract\r\n", status);
    s_state = ST_WAIT_READY;
    s_t0 = HAL_GetTick();
    s_ready_count = 0;
  }
}

/* PE_FSM read with a grace period: 1 = read, 0 = failed but still retrying, -1 = error reported */
static int read_pe(uint8_t *pe, uint32_t now)
{
  if (stusb_read_pe_state(pe) == HAL_OK)
  {
    s_i2c_failing = false;
    return 1;
  }
  if (!s_i2c_failing)
  {
    s_i2c_failing = true;
    s_i2c_fail_t0 = now;
  }
  if (now - s_i2c_fail_t0 < USBPD_I2C_RETRY_MS)
  {
    return 0;
  }
  s_i2c_failing = false;
  fail_no_answer("PE_FSM read");
  return -1;
}

/* Device found: configure PDOs and start the renegotiation, or skip it when not needed. */
static void configure(void)
{
  bool attached = false;
  uint8_t count = 0;
  uint32_t pdo[3];

  if (stusb_clear_alerts(NULL) != HAL_OK || stusb_set_alert_mask(USBPD_ALERT_MASK) != HAL_OK ||
      stusb_is_attached(&attached) != HAL_OK || stusb_read_pdo_count(&count) != HAL_OK ||
      stusb_read_snk_pdo(1, &pdo[0]) != HAL_OK || stusb_read_snk_pdo(2, &pdo[1]) != HAL_OK ||
      stusb_read_snk_pdo(3, &pdo[2]) != HAL_OK || !read_contract())
  {
    fail_no_answer("I2C read during configuration");
    return;
  }
  if (!attached)
  {
    fail("STUSB4500 reports no USB-C attach");
    return;
  }

  printf("[pd] sink PDOs before (%u active):\r\n", count);
  print_pdo("PDO1", pdo[0]);
  print_pdo("PDO2", pdo[1]);
  print_pdo("PDO3", pdo[2]);
  print_contract("contract before");

  const bool pdos_set = (count == 3u) && (pdo[1] == TARGET_PDO) && (pdo[2] == TARGET_PDO);
  if (pdos_set && contract_ok(&s_contract))
  {
    printf("[pd] PDOs already set and 20 V / 2.5 A contract in place: no renegotiation\r\n");
    finish(USBPD_RESULT_OK_20V);
    return;
  }
  if (s_attempts >= USBPD_MAX_ATTEMPTS)
  {
    printf("[pd] %u renegotiations lost power: not trying again\r\n", s_attempts);
    finish(contract_ok(&s_contract) ? USBPD_RESULT_OK_20V : USBPD_RESULT_INCOMPATIBLE);
    return;
  }

  if (stusb_write_snk_pdo(2, TARGET_PDO) != HAL_OK || stusb_write_snk_pdo(3, TARGET_PDO) != HAL_OK ||
      stusb_write_pdo_count(3) != HAL_OK)
  {
    fail("PDO write");
    return;
  }
  if (stusb_read_snk_pdo(2, &pdo[1]) != HAL_OK || stusb_read_snk_pdo(3, &pdo[2]) != HAL_OK ||
      stusb_read_pdo_count(&count) != HAL_OK || pdo[1] != TARGET_PDO || pdo[2] != TARGET_PDO || count != 3u)
  {
    fail("PDO read-back mismatch");
    return;
  }
  printf("[pd] PDO2 and PDO3 set to 20 V / 2.5 A, sending Soft_Reset\r\n");

  s_attempts++;
  if (stusb_send_soft_reset() != HAL_OK)
  {
    fail("Soft_Reset command");
    return;
  }
  s_state = ST_WAIT_LEAVE_READY;
  s_t0 = HAL_GetTick();
  s_renegotiating = true;
}

void usbpd_start(void)
{
  stusb_init(&hi2c3);
  s_result = USBPD_RESULT_NONE;
  s_contract = (usbpd_contract_t){ 0 };
  s_state = ST_PROBE;
  s_t0 = HAL_GetTick();
  s_last_poll = s_t0 - USBPD_PROBE_INTERVAL_MS;
  s_alert_flag = false;
  s_i2c_failing = false;
  s_no_answer = false;
}

void usbpd_stop(void)
{
  if (s_renegotiating)
  {
    printf("[pd] power lost during negotiation (attempt %u)\r\n", s_attempts);
  }
  s_state = ST_IDLE;
  s_result = USBPD_RESULT_NONE;
  s_renegotiating = false;
  s_no_answer = false;
}

void usbpd_on_alert(void)
{
  s_alert_flag = true;
}

void usbpd_poll(void)
{
  const uint32_t now = HAL_GetTick();

  switch (s_state)
  {
    case ST_IDLE:
      break;

    case ST_PROBE:
      if (now - s_last_poll >= USBPD_PROBE_INTERVAL_MS)
      {
        uint8_t id = 0;
        s_last_poll = now;
        if (stusb_read_device_id(&id) == HAL_OK)
        {
          if (id != STUSB_DEVICE_ID_A && id != STUSB_DEVICE_ID_B)
          {
            printf("[pd] unexpected device ID 0x%02X\r\n", id);
            fail("not an STUSB4500");
            break;
          }
          printf("[pd] STUSB4500 found (ID 0x%02X) after %lu ms\r\n", id, (unsigned long)(now - s_t0));
          s_state = ST_WAIT_SETTLE;
          s_t0 = now;
          s_ready_count = 0;
        }
        else if (now - s_t0 >= USBPD_PROBE_TIMEOUT_MS)
        {
          fail_no_answer("STUSB4500 does not answer at 0x28");
        }
      }
      break;

    case ST_WAIT_SETTLE:
      if (now - s_last_poll >= USBPD_POLL_INTERVAL_MS)
      {
        uint8_t pe = 0;
        s_last_poll = now;
        if (read_pe(&pe, now) != 1)
        {
          break;
        }
        s_ready_count = (pe == STUSB_PE_SNK_READY) ? (uint8_t)(s_ready_count + 1u) : 0u;
        if (s_ready_count >= 2u)
        {
          printf("[pd] start-up contract after %lu ms\r\n", (unsigned long)(now - s_t0));
          configure();
        }
        else if (now - s_t0 >= USBPD_SETTLE_MS)
        {
          if (!read_contract())
          {
            fail("RDO read");
            break;
          }
          if (s_contract.rdo == 0u)
          {
            printf("[pd] no PD contract after %u ms (PE_FSM 0x%02X): USB-C supply without PD, 5 V only\r\n",
                   (unsigned)USBPD_SETTLE_MS, pe);
            print_contract("contract");
            (void)stusb_clear_alerts(NULL);    /* start-up alerts are settled by this decision */
            s_alert_flag = false;
            finish(USBPD_RESULT_INCOMPATIBLE);
          }
          else
          {
            printf("[pd] PE_FSM 0x%02X after %u ms, contract present: continuing\r\n", pe, (unsigned)USBPD_SETTLE_MS);
            configure();
          }
        }
      }
      break;

    case ST_WAIT_LEAVE_READY:
    {
      uint8_t pe = 0;
      service_alert();
      if (read_pe(&pe, now) != 1)
      {
        break;
      }
      if (pe != STUSB_PE_SNK_READY || now - s_t0 >= USBPD_LEAVE_READY_MS)
      {
        s_state = ST_WAIT_READY;
        s_ready_count = 0;
        s_last_poll = now;
      }
      break;
    }

    case ST_WAIT_READY:
      service_alert();
      if (now - s_last_poll >= USBPD_POLL_INTERVAL_MS)
      {
        uint8_t pe = 0;
        s_last_poll = now;
        if (read_pe(&pe, now) != 1)
        {
          break;
        }
        s_ready_count = (pe == STUSB_PE_SNK_READY) ? (uint8_t)(s_ready_count + 1u) : 0u;
        if (s_ready_count >= 2u)
        {
          printf("[pd] policy engine ready after %lu ms\r\n", (unsigned long)(now - s_t0));
          evaluate("contract");
        }
        else if (now - s_t0 >= USBPD_NEGOTIATION_MS)
        {
          printf("[pd] PE_FSM 0x%02X after %u ms\r\n", pe, (unsigned)USBPD_NEGOTIATION_MS);
          if (read_contract() && s_contract.rdo == 0u)
          {
            /* No PD contract at all: a USB-C supply without PD, not a driver fault */
            printf("[pd] no PD contract: USB-C supply without PD, 5 V only\r\n");
            finish(USBPD_RESULT_INCOMPATIBLE);
          }
          else
          {
            fail("negotiation timeout");
          }
        }
      }
      break;

    case ST_DONE:
      service_alert();
      break;
  }
}

bool usbpd_no_answer(void)
{
  return s_no_answer;
}

usbpd_result_t usbpd_result(void)
{
  return s_result;
}

const usbpd_contract_t *usbpd_contract(void)
{
  return &s_contract;
}

const char *usbpd_result_name(usbpd_result_t r)
{
  switch (r)
  {
    case USBPD_RESULT_OK_20V:       return "20 V / 2.5 A contract";
    case USBPD_RESULT_INCOMPATIBLE: return "incompatible supply";
    case USBPD_RESULT_ERROR:        return "error";
    default:                        return "none";
  }
}
