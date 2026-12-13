# 1033 Pin Plan — Nucleo-G474RE (STM32G474RET6, LQFP64)

Status: **draft for CubeMX** (2026-12-12). Pin functions checked against the STM32CubeMX database
(`STM32G474R(B-C-E)Tx.xml` and the NUCLEO-G474RE board file). All signals go to the extension board
through the Morpho headers (CN7 / CN10), with several GND pins.

## Pins already used by the Nucleo (do not use for the extension board)

| Pin | Nucleo use | Notes |
|---|---|---|
| PA13, PA14 | SWDIO, SWCLK (ST-LINK) | Debugger |
| PB3 | SWO (ST-LINK) | Kept free for trace output |
| PA2, PA3 | LPUART1 TX/RX → ST-LINK virtual COM port | Kept for debug printf |
| PF0, PF1 | HSE 24 MHz crystal | |
| PC14, PC15 | LSE 32.768 kHz crystal | |
| PC13 | B1 blue user button | Free to use as a spare button in firmware |
| PG10 | NRST | |
| PB8 | **BOOT0** | Avoid: a pull-up on this pin at reset can start the ROM bootloader |
| PA5 | LD2 green LED | Shared with SPI1_SCK below; LD2 will flicker while the display updates (harmless) |

## Extension board signals

| Function | Signal | Pin | CubeMX mode | Notes |
|---|---|---|---|---|
| **Audio (I2S2 → TAS5825P)** | I2S2_CK (SCLK) | PB13 | I2S2, Half-Duplex Master, transmit | |
| | I2S2_WS (LRCLK) | PB12 | | |
| | I2S2_SD (SDIN) | PB15 | | |
| | (I2S2_MCK) | PC6 | *not enabled* | Not needed: the TAS5825P has no MCLK pin and clocks from SCLK (32 or 64 × fs; TI SLASET9A). PC6 stays free |
| **Control I2C (I2C3)** | I2C3_SCL | PC8 | I2C3 | Shared by the TAS5825P and the STUSB4500 (default addresses differ: STUSB4500 0x28, TAS5825P 0x4C–0x4F). Pull-ups on the extension board to its 3V3 |
| | I2C3_SDA | PC9 | | |
| **SD card (SPI3)** | SPI3_SCK | PC10 | SPI3, Full-Duplex Master | |
| | SPI3_MISO | PC11 | | Pull-up on the extension board (SD SPI mode) |
| | SPI3_MOSI | PC12 | | |
| | SD_CS | PD2 | GPIO_Output, start low | Driven high by firmware once EXT_3V3_SENSE is high |
| | SD_DET | PC7 | GPIO_EXTI7, both edges, pull-up | Card-detect switch (GCT MEM2061, normally closed to the grounded shell): **low = no card, high = card inserted**. Wire one CD pad to PC7 with a pull-up; the shell pads must go to GND |
| **Display (SPI1, ST7735)** | SPI1_SCK | PA5 | SPI1, Transmit Only Master | Shared with LD2 |
| | SPI1_MOSI | PA7 | | |
| | LCD_CS | PA4 | GPIO_Output, start low | Driven high by firmware once EXT_3V3_SENSE is high |
| | LCD_DC | PA6 | GPIO_Output | |
| | LCD_RST | PB0 | GPIO_Output, start low | |
| | LCD_BL | PB6 | TIM4_CH1 PWM, **active low** | Backlight brightness. Drives the gate of P-FET Q2 (DMG2305UX); low = backlight on, so use inverted PWM polarity. R9 (10 kΩ) holds it off until firmware drives the pin. LED current is set by R8 (15 Ω): ~15 mA typical, up to ~25 mA with a low-V_F LED, so cap the maximum duty so the average stays ≤ 20 mA |
| **Amplifier control** | TAS_PDN | PB14 | GPIO_Output, start low | Keeps the amp powered down until set up |
| | TAS_FAULT | PC4 | GPIO_EXTI4, falling edge, pull-up | TAS5825P FAULTZ (open-drain) |
| **USB PD** | PD_ALERT | PC3 | GPIO_EXTI3, falling edge, pull-up | STUSB4500 ALERT# (open-drain) |
| **Buttons** | BTN_PLAY | PC0 | GPIO_EXTI0, falling edge, pull-up | Play/Pause |
| | BTN_NEXT | PC1 | GPIO_EXTI1, falling edge, pull-up | Next Track |
| **Power sense** | EXT_3V3_SENSE | PC2 | GPIO_EXTI2, both edges, **pull-down** | Through a series resistor (~10 kΩ) on the extension board, so the extension 3V3 cannot back-power the Nucleo |

Every interrupt input uses a different EXTI line (0, 1, 2, 3, 4, 7), and none collides with B1 (EXTI13).

## Free pins left for later
PA0, PA1, PA8, PA9, PA10, PA11, PA12, PA15, PB1, PB2, PB4, PB5, PB7, PB9, PB10, PB11, PC5, PC6, PC13 (B1).

## Power-up rule (from the project plan)
The firmware keeps every extension-board signal idle (outputs low or high-impedance) until EXT_3V3_SENSE
is high, and returns them to idle when it goes low. On the extension board, put series resistors
(≈33–100 Ω) on the SPI / I2S lines driven into the Nucleo or out to unpowered parts, to limit current
through ESD diodes while one board is unpowered.

## Clock notes
- SYSCLK 170 MHz: HSE 24 MHz, PLLM /6, PLLN ×85, PLLR /2. AHB 170 MHz, APB2 170 MHz.
- **APB1 /2 = 85 MHz**, so SPI3 can reach the SD card's ≤400 kHz start-up clock (85 MHz /256 = 332 kHz).
  SPI3 then runs at /4 = 21.25 MHz for data (SD SPI-mode limit 25 MHz). APB1 timers still run at 170 MHz.
- SPI1 (APB2) /16 = 10.6 MHz for the ST7735.
- I2S2 clocked from SYSCLK (170 MHz). The HAL rounds the divider at run time (stm32g4xx_hal_i2s.c), giving
  44.1 kHz → 44.27 kHz (+0.39 %, ≈7 cents) and 48 kHz → 47.86 kHz (−0.29 %), for both 16-bit and
  16-bit-in-32-bit frames. CubeMX's display (43.904 kHz) does not match what the HAL actually programs.
  Acceptable for this test; an exact rate would need an external clock on I2S_CKIN.

## USB PD start-up (firmware)
The STUSB4500's factory defaults (PDO2 15 V / 1.5 A, PDO3 20 V / 1.0 A; DS12499 Table 16) would accept
a 15 V or a 20 V / 1 A contract, so on **every power-up** the firmware must:
1. Wait for EXT_3V3_SENSE high (the extension board's 3V3, and so the I2C pull-ups, is up).
2. Write PDO2 and PDO3 = **20 V, 2.5 A** into the STUSB4500's working registers over I2C3
   (7-bit address 0x28; ADDR0 and ADDR1 are grounded). The NVM is left at its factory values.
3. Restart the PD negotiation (soft reset) so the source is asked again with the new PDOs.
4. Wait until that negotiation has finished (ALERT on PD_ALERT, with a timeout).
5. Read the negotiated contract. If it is 20 V at 2.5 A, release TAS_PDN and allow playback;
   otherwise show "incompatible supply" on the display and keep TAS_PDN low.

With no 20 V / 2.5 A match the STUSB4500 settles on a 5 V contract with the capability-mismatch flag
set. The "20V" rail carries whatever was negotiated (5 V at first, every time), and POWER_OK2 / POWER_OK3
are not used. The TPS560430 buck (4–36 V input) makes the extension 3V3 from any of these, even 5 V.
