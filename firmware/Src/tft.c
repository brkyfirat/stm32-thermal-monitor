/*
 * ST7735 TFT surucusu - SPI1 register seviyesinde (HAL yok)
 *   PA5 = SCK, PA7 = MOSI, PA4 = CS, PA3 = DC (0: komut, 1: veri), PA2 = RST
 */
#include "stm32f1xx.h"
#include "tft.h"
#include "font5x7.h"

extern void delay_ms(uint32_t ms);              /* main.c'de tanimli */

/* Ekran yonu ve modul farkliliklari icin ayarlar:
 * TFT_MADCTL: 0x60 = yatay (MX + MV). Renkler kirmizi/mavi ters ciksa 0x68 yap (BGR biti).
 * Goruntu kenardan 1-2 piksel kayiksa X_OFF / Y_OFF ile duzelt. */
#define TFT_MADCTL 0x60
#define X_OFF 0
#define Y_OFF 0

#define CS_LOW()   (GPIOA->BRR  = (1u << 4))
#define CS_HIGH()  (GPIOA->BSRR = (1u << 4))
#define DC_CMD()   (GPIOA->BRR  = (1u << 3))
#define DC_DATA()  (GPIOA->BSRR = (1u << 3))
#define RST_LOW()  (GPIOA->BRR  = (1u << 2))
#define RST_HIGH() (GPIOA->BSRR = (1u << 2))

static void spi1_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_SPI1EN;

    /* PA2, PA3, PA4: genel amacli cikis push-pull 50 MHz (0x3)
     * PA5 (SCK), PA7 (MOSI): alternatif fonksiyon push-pull 50 MHz (0xB) */
    GPIOA->CRL &= ~((0xFu << 8) | (0xFu << 12) | (0xFu << 16) | (0xFu << 20) | (0xFu << 28));
    GPIOA->CRL |=  ((0x3u << 8) | (0x3u << 12) | (0x3u << 16) | (0xBu << 20) | (0xBu << 28));

    CS_HIGH();
    /* SPI1: master, saat bolucu /8 -> 72 MHz / 8 = 9 MHz (breadboard kablolari icin guvenli),
     * mod 0 (CPOL = 0, CPHA = 0), 8 bit, NSS yazilimla (SSM + SSI) */
    SPI1->CR1 = SPI_CR1_MSTR | (2u << SPI_CR1_BR_Pos) | SPI_CR1_SSM | SPI_CR1_SSI;
    SPI1->CR1 |= SPI_CR1_SPE;                    /* SPI'yi ac */
}

static void spi_send(uint8_t b) {
    while (!(SPI1->SR & SPI_SR_TXE)) { }         /* gonderim tamponu bos olsun */
    *(volatile uint8_t *)&SPI1->DR = b;
}

static void spi_wait_done(void) {
    while (!(SPI1->SR & SPI_SR_TXE)) { }
    while (SPI1->SR & SPI_SR_BSY) { }            /* son bit de cikana kadar bekle */
}

static void tft_cmd(uint8_t c) {
    spi_wait_done();
    DC_CMD(); CS_LOW();
    spi_send(c);
    spi_wait_done();
    DC_DATA();                                   /* komuttan sonra gelecekler veri */
}

static void tft_data(uint8_t d) { spi_send(d); }

static void tft_cmd_data(uint8_t c, const uint8_t *d, int n) {
    tft_cmd(c);
    for (int i = 0; i < n; i++) tft_data(d[i]);
    spi_wait_done();
    CS_HIGH();
}

void tft_init(void) {
    spi1_init();

    RST_HIGH(); delay_ms(5);                     /* donanim reseti */
    RST_LOW();  delay_ms(20);
    RST_HIGH(); delay_ms(150);

    tft_cmd_data(0x01, 0, 0); delay_ms(150);     /* SWRESET: yazilim reseti */
    tft_cmd_data(0x11, 0, 0); delay_ms(255);     /* SLPOUT: uyku modundan cik */

    static const uint8_t frm[]  = {0x01, 0x2C, 0x2D};
    static const uint8_t frm3[] = {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D};
    tft_cmd_data(0xB1, frm, 3);                  /* FRMCTR1-3: kare hizi ayarlari */
    tft_cmd_data(0xB2, frm, 3);
    tft_cmd_data(0xB3, frm3, 6);
    static const uint8_t inv[] = {0x07};          tft_cmd_data(0xB4, inv, 1);  /* INVCTR */
    static const uint8_t p1[]  = {0xA2, 0x02, 0x84}; tft_cmd_data(0xC0, p1, 3); /* guc ayarlari */
    static const uint8_t p2[]  = {0xC5};          tft_cmd_data(0xC1, p2, 1);
    static const uint8_t p3[]  = {0x0A, 0x00};    tft_cmd_data(0xC2, p3, 2);
    static const uint8_t p4[]  = {0x8A, 0x2A};    tft_cmd_data(0xC3, p4, 2);
    static const uint8_t p5[]  = {0x8A, 0xEE};    tft_cmd_data(0xC4, p5, 2);
    static const uint8_t vm[]  = {0x0E};          tft_cmd_data(0xC5, vm, 1);   /* VCOM */
    tft_cmd_data(0x20, 0, 0);                    /* INVOFF: renkleri ters cevirme */
    static const uint8_t mad[] = {TFT_MADCTL};    tft_cmd_data(0x36, mad, 1);  /* MADCTL: yon */
    static const uint8_t col[] = {0x05};          tft_cmd_data(0x3A, col, 1);  /* COLMOD: 16 bit renk */
    static const uint8_t gp[] = {0x02,0x1C,0x07,0x12,0x37,0x32,0x29,0x2D,0x29,0x25,0x2B,0x39,0x00,0x01,0x03,0x10};
    static const uint8_t gn[] = {0x03,0x1D,0x07,0x06,0x2E,0x2C,0x29,0x2D,0x2E,0x2E,0x37,0x3F,0x00,0x00,0x02,0x10};
    tft_cmd_data(0xE0, gp, 16);                  /* gamma + */
    tft_cmd_data(0xE1, gn, 16);                  /* gamma - */
    tft_cmd_data(0x13, 0, 0); delay_ms(10);      /* NORON: normal goruntu modu */
    tft_cmd_data(0x29, 0, 0); delay_ms(100);     /* DISPON: ekrani ac */
}

/* Cizilecek dikdortgen pencereyi sec (CASET + RASET), ardindan RAMWR ile piksel gonder */
void tft_window(int x0, int y0, int x1, int y1) {
    uint8_t c[4] = {0, (uint8_t)(x0 + X_OFF), 0, (uint8_t)(x1 + X_OFF)};
    uint8_t r[4] = {0, (uint8_t)(y0 + Y_OFF), 0, (uint8_t)(y1 + Y_OFF)};
    tft_cmd_data(0x2A, c, 4);                    /* CASET: sutun araligi */
    tft_cmd_data(0x2B, r, 4);                    /* RASET: satir araligi */
    tft_cmd(0x2C);                               /* RAMWR: bundan sonrasi piksel verisi */
}

void tft_push_pixel(uint16_t color) {
    spi_send((uint8_t)(color >> 8));
    spi_send((uint8_t)color);
}

void tft_push_end(void) {
    spi_wait_done();
    CS_HIGH();
}

void tft_fill_rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > TFT_W) w = TFT_W - x;
    if (y + h > TFT_H) h = TFT_H - y;
    if (w <= 0 || h <= 0) return;
    tft_window(x, y, x + w - 1, y + h - 1);
    for (int32_t i = (int32_t)w * h; i > 0; i--) tft_push_pixel(color);
    tft_push_end();
}

void tft_fill_screen(uint16_t color) { tft_fill_rect(0, 0, TFT_W, TFT_H, color); }

void tft_pixel(int x, int y, uint16_t color) { tft_fill_rect(x, y, 1, 1, color); }

void tft_rect(int x, int y, int w, int h, uint16_t color) {
    tft_fill_rect(x, y, w, 1, color);
    tft_fill_rect(x, y + h - 1, w, 1, color);
    tft_fill_rect(x, y, 1, h, color);
    tft_fill_rect(x + w - 1, y, 1, h, color);
}

/* Bir karakter: 5x7 font + 1 piksel bosluk = 6x8 hucre, scale ile buyutulur */
void tft_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale) {
    const unsigned char *g = &font5x7[(uint8_t)c * 5];
    int w = 6 * scale, h = 8 * scale;
    if (x < 0 || y < 0 || x + w > TFT_W || y + h > TFT_H) return;
    tft_window(x, y, x + w - 1, y + h - 1);
    for (int row = 0; row < 8; row++) {
        for (int sy = 0; sy < scale; sy++) {
            for (int col = 0; col < 6; col++) {
                int on = (col < 5) && ((g[col] >> row) & 1);
                for (int sx = 0; sx < scale; sx++) tft_push_pixel(on ? fg : bg);
            }
        }
    }
    tft_push_end();
}

void tft_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale) {
    while (*s) { tft_char(x, y, *s++, fg, bg, scale); x += 6 * scale; }
}
