
This project will be a test of playback of audio files with the STM32.

Components we will use:
- STM32 microcontroller on a Nucleo board, preferably the Nucleo-G474RE if it can handle all processing
- SD Card, formatted with exFAT, to hold audio files, both .wav and .mp3
- Texas Instruments TAS5825P Class-D audio amplifier
- 2x Focal 100AC speakers
- BuyDisplay.com (East Rising) 0.96" IPS TFT LCD display 80x160 ST7735
- USB PD chip requesting 20V 50W: ST STUSB4500 (I2C readback of the negotiated contract for monitoring)
- ~~20V -> 24V boost converter~~ — dropped (2026-12-12): the TAS5825P runs directly from the 20V PD rail
- 20V -> 3.3V buck converter, exact chip to be determined
- 2 buttons, one is Play/Pause, the other is Next Track
- Firmware set up with STM32CubeMX, and development environment VSCode with STM32 plugins.
- Debugger will be the STLink on-board the Nucleo board
- KiCAD will be used to develop a PCB that will hold the USB PD chip, SD card, control buttons, display, buck converter, and audio amplifier.  This PCB will have a USB-C input for it's own power supply separate from the Nucleo board.
- KiCAD will have the Konnect MCP server installed to allow Claude to assist with PCB development, parts import, design rule checks, fabrication and BOM outputs, and parts sourcing using skills already learned from projects 9013, 1032, and 1030.
- Git will be used to track all development and versioning.

Requirements:
- Stereo output
- Read of both .wav and .mp3 files.  .mp3 files will need real-time decompression
- I2S digital audio output to send to the TI TAS5825P
- I2C communication for configuration of the TI TAS5825P
- SPI communication to read files from the SD card
- exFAT file system parser: FatFs with FF_FS_EXFAT enabled
- SPI communication to the ST7735-controlled display, which will display the audio track title using the filename, and the progress of playback with time remaining
- Monitoring of the USB PD chip to ensure that power has been delivered at the requested 20V 50W, or show an indicator that the USB power supply that is connected is not compatible (i.e. not capable of 20V 50W)
- Layout of the TI TAS5825P in accordance with the datasheet recommendations, particularly with thermal considerations taken into account
- PCB will be a 4-layer PCB ordered from OshPark
- Parts will be sourced in accordance with the parts sourcing skill already developed
- KiCAD will store all imported parts for use in this project in a project-specific library, imported in accordance with the existing KiCad parts import skill
- The extension board connects to the Nucleo through the Morpho headers, using multiple GND pins for a solid common ground
- The extension board's 3V3 buck powers everything on the extension board; it draws no power from the Nucleo's 3V3
- The Nucleo senses the extension board's 3V3 and does not drive any signals to the extension board until that 3V3 is present
- A CubeMX pin plan for the Nucleo-G474RE will be completed before the schematic, so the add-on board's pinout matches the chosen peripheral pins



