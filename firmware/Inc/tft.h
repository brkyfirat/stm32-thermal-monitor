/*
 * ST7735 1.8" TFT (128x160) surucusu - yatay kullanim: 160 x 128
 * SPI1 register seviyesinde (HAL yok).
 *   PA5 = SCK, PA7 = MOSI (modulde "SDA"), PA4 = CS, PA3 = DC (A0), PA2 = RST
 */
#ifndef TFT_DRIVER_H
#define TFT_DRIVER_H

#include <stdint.h>

#define TFT_W 160
#define TFT_H 128

/* RGB565 renk: 5 bit kirmizi, 6 bit yesil, 5 bit mavi */
#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_RED     RGB565(255, 0, 0)
#define C_GREEN   RGB565(0, 255, 0)
#define C_BLUE    RGB565(0, 0, 255)
#define C_YELLOW  RGB565(255, 255, 0)
#define C_ORANGE  RGB565(255, 140, 0)
#define C_GRAY    RGB565(80, 80, 80)

void tft_init(void);
void tft_fill_rect(int x, int y, int w, int h, uint16_t color);
void tft_fill_screen(uint16_t color);
void tft_pixel(int x, int y, uint16_t color);
void tft_rect(int x, int y, int w, int h, uint16_t color);           /* cerceve */
void tft_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale);
void tft_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale);

/* Bir pencereye art arda piksel gondermek icin (harita cizimi) */
void tft_window(int x0, int y0, int x1, int y1);
void tft_push_pixel(uint16_t color);
void tft_push_end(void);

#endif
