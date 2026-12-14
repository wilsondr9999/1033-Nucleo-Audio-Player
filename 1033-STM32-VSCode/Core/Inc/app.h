/**
 * @file    app.h
 * @brief   Application main loop: extension power, USB PD start-up, debug log on LPUART1.
 */
#ifndef APP_H
#define APP_H

void app_init(void);   /* call once after the CubeMX MX_*_Init() calls */
void app_poll(void);   /* call from the main while (1) loop */

#endif /* APP_H */
