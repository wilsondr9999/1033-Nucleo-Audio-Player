# 1033 Nucleo Audio Player

An extension PCB that turns an STM32 Nucleo-64 board into a stereo audio player. It plays .wav and .mp3 files from a microSD card through a Texas Instruments TAS5825P Class-D amplifier, straight to a pair of speakers.

![](img/As-Built.jpg)

![](img/1033%20Nucleo%20Audio%20Player%203D.png)

## Features
- Stereo Class-D amplifier (TI TAS5825P) with digital I2S audio input and an LC output filter on each speaker line.
- microSD card socket for cards formatted with FAT32 or exFAT.
- USB-C power input. An ST STUSB4500 asks the supply for 20V at 2.5A using USB Power Delivery. If the supply can't provide it, the display says so and the amplifier stays off.
- 0.96" color display (80x160) that shows the track title, progress and time remaining.
- Play/Pause and Next buttons, and a rotary knob for volume. Press the knob to adjust the display brightness instead. Both settings are remembered after power-off.
- The board makes its own 3.3V and draws no power from the Nucleo. The firmware keeps all signals to the board idle until that 3.3V is present.

The firmware is written for the NUCLEO-G474RE and decodes MP3 files in real time.

## What You Need
- This board, assembled
- An ST NUCLEO-G474RE, which plugs in underneath through its Morpho headers
- A USB-C Power Delivery supply that can provide 20V at 2.5A (50W) or more, and a USB-C cable
- A USB cable for the Nucleo board, which has its own power
- A microSD card
- Two speakers, wired to the 4-position terminal block

**Other Nucleo-64 boards:** a different Nucleo-64 board may still work for .wav playback, but .mp3 playback needs an MCU with a floating-point unit (FPU) and enough speed to decode MP3 files in real time. Nucleo-64 boards based on the STM32F0 or STM32F1 series, which have no FPU, may not work properly.

**Firmware for other boards:** the firmware and pinout are set up for the NUCLEO-G474RE. Porting the firmware to a different Nucleo-64 board needs a new setup in STM32CubeMX or STM32CubeIDE that follows the [pin plan](1033%20Pin%20Plan.md), and a full recompile.

**Morpho sockets:** the Nucleo-64's Morpho headers have 19 pins per row (2 x 19), but the sockets on the bottom of this board have 20 per row (2 x 20), because those are much more widely available. Plug the board in with the extra pair of sockets hanging past the bottom end of the Nucleo's headers (past pins 37 and 38, nearest this board's bottom edge), not the top. Plugging it in one position off could damage the Nucleo, this board, or both.

**Note:** the speaker outputs are bridge-tied. Never connect either speaker wire to ground, and don't join the two channels' wires together.

## Using It
Copy .wav and .mp3 files to the root folder of the card and insert it. Tracks play in file name order and start over after the last one.

| Format | Supported |
|---|---|
| .wav | PCM, mono or stereo, 16 or 24 bit (24 bit is played as 16 bit) |
| .mp3 | MPEG Layer III, mono or stereo |
| Sample rates | 16, 22.05, 32, 44.1 and 48 kHz |

Files in other formats are skipped.

## Fabrication
The PCB is a 4-layer design, about 70 x 83 mm, made to OSH Park's 4-layer rules. The file [1033 Audio Test OSH Park Gerbers.zip](Fabrication/OSH%20Park%202026-12-14/1033%20Audio%20Test%20OSH%20Park%20Gerbers.zip) is ready to upload to [OSH Park](https://oshpark.com). The specifications used are in [1033 OshPark 4-Layer Specs](1033%20OshPark%204-Layer%20Specs.md).

For a solder stencil, use the [F_Paste](Fabrication/OSH%20Park%202026-12-14/1033%20Extension%20PCB%20for%20Audio%20Test-F_Paste.gtp) Gerber file. A 3D-printable [solder stencil jig](FreeCAD%20Project/Solder%20Stencil%20Jig/) holds the board and lines up the stencil.

## Parts and Assembly
All parts and manufacturer part numbers are in the [BOM](Fabrication/BOM%202026-12-14/1033%20BOM.csv). The display (East Rising ER-TFT0.96-4) is sold by its maker at [BuyDisplay.com](https://www.buydisplay.com/0-96-inch-mini-color-tft-lcd-display-module-80x160-ips-tft-st7735).

Download the [interactive BOM](Fabrication/1033%20Extension%20PCB%20for%20Audio%20Test%202026-12-28%20IBOM.html) and open it in a browser to see where each part goes. There is also a 3D-printable [parts tray](FreeCAD%20Project/Air%20Pick%20Parts%20Tray/) for placing the parts with an air pick.

Several ICs are in leadless packages with thermal pads, so use solder paste and a reflow oven, hot plate or hot air station.

## Firmware
The firmware is in [1033-STM32-VSCode](1033-STM32-VSCode/). It was set up with STM32CubeMX and is built with CMake, using VS Code and ST's STM32Cube extension. Open that folder in VS Code, choose the Debug or Release preset, then build and flash through the Nucleo's on-board ST-LINK. Status messages are sent to the ST-LINK's serial port at 115200 baud.

The [pin plan](1033%20Pin%20Plan.md) lists every signal between the Nucleo and the board, and explains how each part of the firmware works. The [3.3V power budget](1033%203V3%20Power%20Budget.md) covers the board's own supply.

## Repository Contents

| Folder | Contents |
|---|---|
| `KiCAD Project` | Schematics, PCB layout, and the project's own symbol, footprint and 3D model library |
| `1033-STM32-VSCode` | Firmware |
| `Fabrication` | Gerbers, BOM, interactive BOM and parts sourcing |
| `FreeCAD Project` | Solder stencil jig, parts tray and display model |
| `Datasheets` | Datasheets and application notes |

## Licensing
Copyright © 2026 Dan Wilson. Several licenses apply to this repository.

All schematics and circuit board designs (all KiCad files), the files made from them in the Fabrication folder, and all FreeCAD files are licensed under the [CERN Open Hardware Licence Version 2 - Strongly Reciprocal (CERN-OHL-S)](LICENSE-CERN-OHL-S).

The firmware is licensed under the [GNU Affero General Public License v3.0 (AGPL 3.0)](LICENSE-AGPL).

Documentation and pictures are licensed under the [Creative Commons Attribution Share Alike 4.0 International License (CC-BY-SA-4.0)](LICENSE-CC-BY-SA-4.0).

These licenses do not cover work by others, which keeps its own terms: the STMicroelectronics and Arm drivers and the code generated by STM32CubeMX, [FatFs](http://elm-chan.org/fsw/ff/00index_e.html), [minimp3](https://github.com/lieff/minimp3), the display's font and start-up sequence from East Rising, the OldSansBlack font, the manufacturers' datasheets, and the manufacturers' part models.
