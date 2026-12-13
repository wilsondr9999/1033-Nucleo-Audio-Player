# 1033 — 3V3 rail current budget (extension board)

Draft 2026-12-12. The 3V3 buck feeds only the extension board; the Nucleo has its own 3V3.

| Load | Typical | Peak / design | Source |
|---|---|---|---|
| TAS5825P DVDD (3.3 V, play mode, full DSP) | 25.5 mA | 25.5 mA | TI SLASET9A, Electrical Characteristics: I_CC DVDD play mode 25.5 mA (sleep 0.87 mA, shutdown 7.4 µA) |
| STUSB4500 | 0 mA | 0 mA | Powered from VBUS through VDD, VSYS tied to GND (ST DS12499 §6.1.1 recommends this; it is also required for VBUS monitoring). Idle draw 110–210 µA comes from VBUS, not 3V3 |
| microSD card, SPI mode, 21 MHz | ~50–100 mA | 200 mA | Estimate: SD Physical Layer spec allows up to 100 mA in default-speed mode; writes and some cards peak higher, so 200 mA is used as the design peak |
| ER-TFT0.96-4 display logic (VDD) | 8 mA | 10 mA | East Rising ER-TFT0.96-4 datasheet §4.3: I_DD 8 typ / 10 max (sleep 15 µA) |
| ER-TFT0.96-4 backlight (1 white LED) | 18 mA | 20 mA | Datasheet §4.4: I_F 18 typ / 20 max, V_F 3.1 typ / 3.3 max at 18 mA |
| Pull-ups: I2C (2 × 2.2 kΩ), open-drain flags (~6 × 10 kΩ), buttons, card detect | ~2 mA | ~5 mA | Worst case with every line held low |
| 3V3 status LED D4 (Würth 150060GS75000, green) + R38 470 Ω | 1.3 mA | 2 mA | Datasheet I_V vs I_F curve: ~50 mcd at ~1.3 mA, V_F ≈ 2.69 V there; (3.3 − 2.69) / 470 Ω ≈ 1.3 mA. Totals kept at the 2 mA estimate |
| **Total** | **~105–155 mA** | **~265 mA** | |

## Buck converter requirements (from this budget and the plan)
- Output 3.3 V, **≥ 500 mA continuous** (about 1.9× the 265 mA design peak).
- Input **4.5 V to ≥ 24 V operating**, with abs. max ≥ 28 V: it must start and run from 5 V when the source refuses 20 V (so the board can show "incompatible supply"), and from 20 V normally.
- Good light-load efficiency (auto PFM / pulse-skipping), since typical load is only ~105–155 mA.
- Small package that is solderable by hand (SOT-23-6, SOT-563 or similar), with an enable pin.
- Load-side notes: an SD card can pull an inrush step on insertion, so keep local bulk on the card socket's 3V3 and check the buck's load-step response.

## Confirmed along the way
- TAS5825P SCLK supports 32 × fs and 64 × fs (TI SLASET9A, fSCLK), so the planned I2S format of 16-bit data in a 32-bit frame (64 × fs) is supported. The TAS5825P has no MCLK pin.

## Display notes (ER-TFT0.96-4)
- 8-pin 0.5 mm pitch FPC, top-contact ZIF connector (East Rising ER-CON08HT-1). Pinout: 1 LEDA, 2 GND, 3 RESET, 4 RS (D/C), 5 SDA, 6 SCL, 7 VDD, 8 CS.
- Supply 2.5–3.3 V (2.8 V typ), so 3.3 V is at the top of its range; logic inputs are referenced to VDD.
- The backlight has only an anode pin (LEDA); its cathode is on GND. With V_F up to 3.3 V there is almost no headroom from a 3.3 V rail, so LEDA needs a small series resistor and a high-side switch (P-MOSFET) driven by the TIM4 PWM on PB6, not a direct MCU pin.

## Selected buck: TI TPS560430X3FDBVR (2026-12-12)
- 4–36 V in (38 V abs. max), 600 mA, fixed 3.3 V (±0.6 % at 25 °C: 3.28–3.32 V), 1.1 MHz forced PWM, SOT-23-6.
- Fixed-output variant: FB connects straight to VOUT (sense at the load if accuracy there matters); no divider.
- Chosen over PFM parts because forced PWM keeps the switching frequency fixed and out of the audio band; light-load efficiency is irrelevant at ~100 mA minimum load.
- Library: `1033_Parts:[U] Texas Instruments TPS560430X3FDBVR` (KiCad stock SOT-23-6 footprint).
