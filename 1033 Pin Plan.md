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
| | LCD_BL | PB6 | TIM4_CH1 PWM, **active low** | Backlight brightness. Drives the gate of P-FET Q2 (DMP2045U-7); low = backlight on, so use inverted PWM polarity. R9 (10 kΩ) holds it off until firmware drives the pin. LED current is set by R8 (15 Ω): ~15 mA typical, up to ~25 mA with a low-V_F LED, so cap the maximum duty so the average stays ≤ 20 mA |
| **Amplifier control** | TAS_PDN | PB14 | GPIO_Output, start low | Keeps the amp powered down until set up |
| | TAS_FAULT | PC4 | GPIO_EXTI4, falling edge, pull-up | TAS5825P FAULTZ (open-drain) |
| **USB PD** | PD_ALERT | PC3 | GPIO_EXTI3, falling edge, pull-up | STUSB4500 ALERT# (open-drain) |
| **Buttons** | BTN_NEXT | PC0 | GPIO_EXTI0, falling edge, pull-up | Next Track: SW1, silkscreen "Next". Swapped with BTN_PLAY on 2026-12-28 in firmware and schematic net names (the silkscreen labels were on the other switches); copper unchanged |
| | BTN_PLAY | PC1 | GPIO_EXTI1, falling edge, pull-up | Play/Pause: SW2, silkscreen "Play/Pause" |
| **Rotary encoder (SW3, Bourns PEC11R-4220K-S0024)** | ENC_A | PA0 (CN7-28) | TIM2_CH1, Encoder Mode TI1 and TI2 | Bourns suggested filter on the board: 10 kΩ pull-up to the extension 3V3, 10 kΩ series, 10 nF to GND (τ ≈ 100 µs). 24 pulses and 24 detents per turn, so one full quadrature cycle (4 counts) per detent: divide the count by 4 |
| | ENC_B | PA1 (CN7-30) | TIM2_CH2 | Same filter as ENC_A. Swap A/B in firmware (or set the TI1 polarity inverted) if clockwise counts down |
| | ENC_SW | PB5 (CN10-29) | GPIO_EXTI5, falling edge, pull-up | Push switch: same RC debounce as the buttons (10 kΩ pull-up, 100 nF, 1 kΩ series). Low = pressed |
| **Power sense** | EXT_3V3_SENSE | PC2 | GPIO_EXTI2, both edges, **pull-down** | Through a series resistor (~10 kΩ) on the extension board, so the extension 3V3 cannot back-power the Nucleo |

Every interrupt input uses a different EXTI line (0, 1, 2, 3, 4, 5, 7), and none collides with B1 (EXTI13).
TIM2 is used only for the encoder (TIM4 drives LCD_BL).

PA0 can also be wired to the Nucleo's user-button net through solder bridge SB21 (UM2505), which is open by
default. Leave SB21 open. PA1 and PB5 also appear on the Arduino headers (A1 and D4); nothing is plugged in there.

## Free pins left for later
PA8, PA9, PA10, PA11, PA12, PA15, PB1, PB2, PB4, PB7, PB9, PB10, PB11, PC5, PC6, PC13 (B1).

## Volume and brightness control (firmware)
These are my suggestions for the firmware behaviour; only the control scheme itself (rotate = volume, press =
brightness mode) was the user's decision:
- Rotate: TAS5825P digital volume, one step per detent, with a maximum-volume cap.
- Press (ENC_SW): switch to brightness mode; rotating then changes the LCD_BL duty cycle. Press again, or
  about 5 s without rotation, returns to volume mode.
- Brightness: apply a gamma curve so the steps look even, keep a minimum duty so the screen never goes fully
  dark, and keep the maximum-duty cap given for LCD_BL above.
- Save volume and brightness in flash, and restore them at start-up.

Implemented in bring-up stage 6 (2026-12-28, `Core/Src/controls.c`, `Core/Src/settings.c`; tested on the board):
- Encoder on TIM2 (PA0/PA1), 4 counts per detent, read in the main loop; ignored while the extension 3V3
  is off (its pull-ups are unpowered) and resynchronised at power-on. `CONTROLS_ENC_INVERT` if the
  direction is ever wrong (clockwise = up on this board).
- Volume: 1 dB per detent, −60 dB to a **−6 dB cap** (`CONTROLS_VOL_CAP_HALF_DB`; Claude's conservative
  choice, the 20 V PVDD limit is 0 dB). Shown in yellow on the playback screen's top line for 2 s.
- Brightness: press ENC_SW; 10 levels on a gamma 2.2 curve, 4 % to the 80 % cap (level 8 = 50 %, the old
  default); shown in cyan; press again or 5 s idle returns to volume.
- Flash: last page of bank 2 (0x0807F800, dual-bank mode, 2 KB pages, so no stall of code in bank 1);
  the linker script stops the program at 510K. 8-byte records appended, last valid one wins, page erased
  when full. Saved 3 s after the last change, only if different; defaults −20 dB and level 8.

## Power-up rule (from the project plan)
The firmware keeps every extension-board signal idle (outputs low or high-impedance) until EXT_3V3_SENSE
is high, and returns them to idle when it goes low.

Implemented in `Core/Src/ext_power.c` (2026-12-13):
- 3V3 counts as present after 50 ms stable high on PC2, and as gone after 1 ms low.
- Idle: LCD_CS, LCD_DC, LCD_RST, SD_CS, TAS_PDN low; PB6 (LCD_BL) a GPIO output low with TIM4 stopped;
  the SPI1, SPI3 and I2S2 outputs (PA5, PA7, PC10, PC12, PB12, PB13, PB15) switched to GPIO outputs, low,
  because an SPI data line keeps the level of the last bit sent;
  the **internal pull-ups on PC0, PC1, PC3, PC4, PC7 and PB5 are switched off**, since each of those lines
  has its own pull-up to the extension 3V3 and the internal one would feed the unpowered board.
- Active: pull-ups back on, LCD_CS and SD_CS high, SPI/I2S pins back on their peripherals, I2C3
  re-initialised, PB6 back on TIM4_CH1 at 0 % duty
  (pin high with the inverted polarity, so the backlight is off). LCD_RST and TAS_PDN stay low until their
  drivers release them.
- **Back-powering (found in bring-up, 2026-12-28):** with the board unplugged but the Nucleo powered, the
  active lines (SD_CS, LCD_CS, SPI3 MOSI idling high, the internal pull-ups) fed an initialised SD card and
  the display through their input clamp diodes and held the extension 3V3 at 2.65 V: EXT_3V3_SENSE stayed
  high, so the firmware never went idle and the rail never fell (3V3 LED on, display dim). The STUSB4500 is
  powered from VBUS only, so firmware now treats "STUSB4500 not answering on I2C while EXT_3V3_SENSE is high"
  as VBUS gone: every signal goes idle until the sense drops (`ext_power_force_off()`). If the sense stays
  high for 1 s with everything idle, the 3V3 is real: start-up runs again and shows the PD error, with no
  further forced off until the sense has gone low. A later board revision could sense VBUS directly.

No series resistors on the Morpho signal lines (decided 2026-12-12, after checking DS12288 Rev 6):
- Every MCU pin used is FT or TT (PA0, PA1, PA4–PA7, PB0, PB12–PB15, PC1, PC3: TT_a; PC0, PC2: FT_a; PC4: FT_fa;
  PB5, PC7–PC9, PC11: FT_f; PC10, PC12, PD2: FT; PB6: FT_c). Table 15 note 3: positive injection (VIN > VDD)
  is not possible on FT/TT pins. Table 14: VIN max is min(VDD, VDDA) + 4.0 V on FT pins (4.0 V with the
  Nucleo off), 4.0 V on TT pins, 5.5 V on FT_c. So the extension's 3.3 V pull-ups cannot back-power an
  unpowered Nucleo; Table 54 leakage for VIN above VDD is at most 2 µA (TT) / 650 nA (FT).
- I/Os are floating inputs during and after reset (Table 11), so nothing drives an unpowered extension
  board before the firmware runs.
- Edge rate is set in firmware instead of with resistors: OSPEEDR = 01 (medium) gives 4.5–9 ns edges and
  25 MHz at 50 pF (Table 56), enough for SPI3 at 21.25 MHz, SPI1 at 10.6 MHz and I2S2.
- PB6 (LCD_BL) is a UCPD1_CC1 pin: a 5.1 kΩ dead-battery pull-down turns on if PA9 is high. Set
  PWR_CR3.UCPD1_DBDIS = 1 at start-up (pin-table note 6).

## Display (firmware)
- Driver `Core/Src/st7735.c`, screens `Core/Src/ui.c`. Landscape 160 × 80 (MADCTL 0x68, RAM offsets x + 1,
  y + 26, from East Rising's example); set `LCD_ROTATE_180` to 1 if the picture is upside down as mounted.
- Init sequence copied from East Rising's `ST7735_Initial` (Extras zip), including INVON for the IPS panel.
  Font: East Rising's 6 × 12 ASCII table, so 26 characters × 6 lines at scale 1.
- SPI1 at 10.6 MHz, inside the ST7735S's 66 ns minimum write cycle (15 MHz). Transfers are blocking for now
  (full-screen clear ≈ 20 ms); add SPI1 DMA if redraws ever disturb audio.
- Every display transfer checks EXT_3V3_SENSE first and stops if the 3V3 is gone.
- Backlight capped at 80 % duty (`LCD_BL_MAX_PCT`), start-up brightness 50 %.

## SD card (firmware)
- Driver `Core/Src/sd_spi.c` (SPI mode per the SD Physical Layer Simplified Specification): 80 clocks with
  CS high, CMD0, CMD8 (2.7–3.6 V, pattern 0xAA), ACMD41 with HCS (1 s limit), CMD58 for SDHC/SDXC block
  addressing, CMD16 for standard-capacity cards, CMD9 for the capacity. Single and multi-block read and
  write (CMD17/18, CMD24/25). Start-up at 332 kHz, then 21.25 MHz. Transfers are blocking for now (SPI3 DMA
  channels are configured in CubeMX for later).
- FatFs glue in the USER CODE sections of `FATFS/Target/user_diskio.c`. FatFs R0.12c with exFAT and long
  file names (code page 850).
- `Core/Src/media.c`: card detect on PC7 (high = inserted) with 200 ms debounce, mount on insertion,
  unmount on removal or when the extension 3V3 goes, and a scan of the root folder for `.wav` and `.mp3`
  files (hidden and system files skipped). The list goes to the serial port; the Power OK screen shows the
  number of audio files, or "Insert SD card".

## Audio playback (firmware)
- **TAS5825P** (`Core/Src/tas5825p.c`, TI SLASET9A): I2C address **0x4C** (ADR to GND through R20, 0 Ω),
  die ID 0x97 checked at start-up. Sequence from section 9.5.3: I2S clocks running → PDN high → Hi-Z with
  the DSP enabled → 5 ms → settings → Play. Shutdown: Hi-Z → 6 ms → PDN low.
- **FAULTZ is on the TAS5825P's GPIO0** (pin 9 → PC4), so the firmware sets GPIO0_SEL = 1011 (FAULTZ) and
  GPIO0 as an output. Before that the line only sees R16's pull-up.
- Settings (my choices, to review): AGAIN −3.5 dB, because 0 dB means a 29.5 V peak output, above the
  20 V PVDD (−3.5 dB → 19.7 V peak); digital volume −20 dB until volume control exists (max 0 dB);
  switching frequency, modulation and BTL left at reset (384 kHz, BD, BTL); FS mode set by hand
  (44.1 kHz needs it), I2S format.
- **DSP configuration:** TI's documented flow loads a configuration from their PPC3 tool between Hi-Z and
  Play. The firmware writes only book 0 / page 0 registers and leaves the DSP at its power-up defaults;
  `tas_apply_ppc3_config()` is the place for a PPC3 export if the default does not pass audio, or for
  speaker EQ. **First thing to check on hardware.**
- **Left and right are swapped in firmware** (`AUDIO_SWAP_LR` in `Core/Inc/audio_out.h`): the TAS5825P plays
  the I2S left channel on OUT_A (SLASET9A 9.4.2.1), but the board wires OUT_A to the R+/R- terminals and OUT_B
  to L+/L-. Found 2027-01-01 with a left-only test file. In the fault registers, CH1 is therefore the R
  terminals and CH2 the L terminals. Set it to 0 if a later board revision changes the wiring.
- **I2S2 output** (`Core/Src/audio_out.c`): circular DMA over two halves of 2048 stereo frames (46 ms at
  44.1 kHz); the main loop refills the half just played and counts late refills as underruns. Rates
  16, 22.05, 32, 44.1 and 48 kHz (actual rates within 0.4 %, see clock notes).
- **WAV** (`Core/Src/wav.c`, `Core/Src/player.c`): PCM and WAVE_FORMAT_EXTENSIBLE/PCM, mono or stereo,
  16 or 24-bit (24-bit cut to 16). 16-bit stereo is read straight into the DMA buffer. Files play in
  directory order and loop; MP3 and unsupported WAV files are skipped (logged).
- **Playback runs only** with the extension 3V3 on, a 20 V / 2.5 A contract and audio files on the card;
  TAS_PDN stays low otherwise. Losing the contract or pulling the card shuts the amplifier down properly;
  losing the 3V3 drops PDN at once.
- **Buttons:** Play/Pause (PC1, swapped 2026-12-28) mutes with the TAS5825P's volume ramp and feeds silence; Next (PC0) skips
  to the next file. 250 ms lock-out on top of the board's RC debounce.
- **FAULTZ** (PC4 falling): fault registers 0x70–0x73 logged to the serial port, then cleared.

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
4. Wait until that negotiation has finished: the STUSB4500's policy engine (PE_FSM register 0x29) leaves
   and returns to PE_SNK_READY, with a 2 s timeout. ALERT on PD_ALERT is cleared as it comes and, after the
   contract is settled, triggers a re-check.
5. Read the negotiated contract. If it is 20 V at 2.5 A, release TAS_PDN and allow playback;
   otherwise show "incompatible supply" on the display and keep TAS_PDN low.

The RDO (register 0x91) gives the source PDO position, the requested current and the capability-mismatch
flag, but not the voltage. The source's PDO1 is always 5 V (USB PD rule) and the only sink PDOs above 5 V
are PDO2/PDO3 at 20 V / 2.5 A, so the firmware accepts **position ≥ 2, no mismatch, 2.5 A requested** as
the 20 V / 2.5 A contract. If the PDOs are already set and that contract is in place (e.g. after a
debugger reset), no renegotiation is sent. If power is lost during renegotiation three times in a row
(a source answering with a Hard Reset), the firmware stops renegotiating and only reports the contract.
Implemented in `Core/Src/usbpd.c` and `Core/Src/stusb4500.c`; register addresses from ST UM2650 Rev 2 and
ST's STSW-STUSB003 driver (github.com/usb-c/STUSB4500).

With no 20 V / 2.5 A match the STUSB4500 settles on a 5 V contract with the capability-mismatch flag
set. The "20V" rail carries whatever was negotiated (5 V at first, every time), and POWER_OK2 / POWER_OK3
are not used. The TPS560430 buck (4–36 V input) makes the extension 3V3 from any of these, even 5 V.
