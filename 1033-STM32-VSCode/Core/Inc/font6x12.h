/**
 * @file    font6x12.h
 * @brief   6 x 12 ASCII font for the ST7735S display (see font6x12.c).
 */
#ifndef FONT6X12_H_INCLUDED
#define FONT6X12_H_INCLUDED

#include <stdint.h>

#define FONT6X12_W     6u
#define FONT6X12_H     12u
#define FONT6X12_FIRST 0x20u
#define FONT6X12_COUNT 95u

extern const uint8_t font6x12[FONT6X12_COUNT][FONT6X12_H];

#endif /* FONT6X12_H_INCLUDED */
