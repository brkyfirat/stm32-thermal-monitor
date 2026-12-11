/*
 * EEE212 Scanning Thermal Monitor - Asama 1
 * Asama 0: 72 MHz saat, SysTick (1 ms), USART1 printf, LED (PC13)
 * Asama 1: TIM2 ile iki servo PWM (PA0 = pan, PA1 = tilt), lazer (PB12), 12x9 zigzag tarama
 * Asama 2: I2C1 (PB6 = SCL, PB7 = SDA), 100 kHz, MLX90614 okuma (SYS-001)
 * Asama 3: SPI1 + ST7735 TFT (tft.c), test ekrani, renk paleti
 * Asama 4-6: bloklamayan tarama durum makinesi (SYS-003..005), harita (SYS-006, 007),
 *            uyari / alarm mantigi (SYS-008..010), buzzer TIM3 (PB0), buton EXTI (PB13),
 *            test pinleri: TP1 = PB8 (tarama), TP2 = PB9 (cizim), TP3 = PB15 (alarm)
 * Ek: ham deger ekrani (Buton 2 = PB14 ile ana ekran <-> RAW DATA arasinda gecis)
 * Bonus: lazerle isaretleme - alarmda, iki tarama arasindaki boslukta servolar
 *        sicak hucreye doner ve lazer yanip soner. Tarama zamanlamasi degismez.
 * HAL kullanilmiyor: tum ayarlar register seviyesinde (CMSIS tanimlari ile).
 */
#include "stm32f1xx.h"
#include <stdio.h>
#include "tft.h"

/* Keil'in baslangic dosyasi (system_stm32f10x.c) bu ikisini zaten tanimlar.
 * Tanimlamayan ortamlar icin (ornegin bos projeler) zayif (weak) yedekler: */
__attribute__((weak)) uint32_t SystemCoreClock = 8000000;   /* reset sonrasi 8 MHz (HSI) */
__attribute__((weak)) void SystemInit(void) { }             /* saati main() icinde ayarliyoruz */

/* ---------- Zaman sayaci (SysTick) ---------- */
static volatile uint32_t ms_ticks = 0;          /* acilistan beri gecen ms */

static void buttons_tick(void);                  /* asagida tanimli: buton dogrulama */

void SysTick_Handler(void) {                     /* her 1 ms'de bir kesme */
    ms_ticks++;
    buttons_tick();
}

uint32_t millis(void) { return ms_ticks; }

void delay_ms(uint32_t ms) {
    uint32_t start = ms_ticks;
    while ((ms_ticks - start) < ms) { }
}

/* ---------- 72 MHz saat ayari ---------- */
/* 8 MHz harici kristal (HSE) x 9 (PLL) = 72 MHz SYSCLK
 * AHB = 72 MHz, APB2 = 72 MHz, APB1 = 36 MHz (APB1 en fazla 36 MHz olabilir) */
static void clock_init_72mhz(void) {
    /* Baslangic kodu PLL'i zaten acmis olabilir. PLL ayarlari sadece PLL kapaliyken
     * degistirilebildigi icin once dahili 8 MHz (HSI) saate gecip PLL'i kapatiyoruz. */
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) { }
    RCC->CFGR &= ~RCC_CFGR_SW;                   /* sistem saati = HSI */
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI) { }
    RCC->CR &= ~RCC_CR_PLLON;                    /* PLL'i kapat */
    while (RCC->CR & RCC_CR_PLLRDY) { }

    RCC->CR |= RCC_CR_HSEON;                     /* harici kristali ac */
    while (!(RCC->CR & RCC_CR_HSERDY)) { }       /* kararli olmasini bekle */

    /* 72 MHz'de flash'tan okuma icin 2 bekleme durumu + on bellek */
    FLASH->ACR = FLASH_ACR_PRFTBE | FLASH_ACR_LATENCY_2;

    RCC->CFGR &= ~(RCC_CFGR_PLLSRC | RCC_CFGR_PLLMULL | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2 | RCC_CFGR_HPRE);
    RCC->CFGR |= RCC_CFGR_PLLSRC                 /* PLL girisi = HSE */
               | RCC_CFGR_PLLMULL9               /* x9 -> 72 MHz */
               | RCC_CFGR_PPRE1_DIV2;            /* APB1 = 72/2 = 36 MHz */

    RCC->CR |= RCC_CR_PLLON;                     /* PLL'i ac */
    while (!(RCC->CR & RCC_CR_PLLRDY)) { }       /* kilitlenmesini bekle */

    RCC->CFGR |= RCC_CFGR_SW_PLL;                /* sistem saati = PLL */
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }

    SystemCoreClock = 72000000;
}

/* ---------- LED: PC13 (Blue Pill uzerindeki LED, LOW = yanar) ---------- */
static void led_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;          /* GPIOC saatini ac */
    GPIOC->CRH &= ~(0xFu << 20);                 /* PC13 ayar bitlerini temizle */
    GPIOC->CRH |=  (0x2u << 20);                 /* MODE=10 (cikis 2 MHz), CNF=00 (push-pull) */
    GPIOC->BSRR = GPIO_BSRR_BS13;                /* baslangicta sondur (HIGH) */
}

static void led_toggle(void) { GPIOC->ODR ^= GPIO_ODR_ODR13; }

/* ---------- USART1: PA9 = TX, PA10 = RX, 115200 baud ---------- */
static void uart1_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN;

    /* PA9 (TX): alternatif fonksiyon push-pull, 50 MHz -> MODE=11, CNF=10 -> 0xB */
    GPIOA->CRH &= ~(0xFu << 4);
    GPIOA->CRH |=  (0xBu << 4);
    /* PA10 (RX): giris, floating -> MODE=00, CNF=01 -> 0x4 */
    GPIOA->CRH &= ~(0xFu << 8);
    GPIOA->CRH |=  (0x4u << 8);

    /* Baud: APB2 72 MHz / 115200 = 625 */
    USART1->BRR = 625;
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;  /* gonder + al + ac */
}

static void uart1_putc(char c) {
    while (!(USART1->SR & USART_SR_TXE)) { }     /* gonderim tamponu bosalsin */
    USART1->DR = (uint8_t)c;
}

/* printf'in ciktisini UART'a yonlendir.
 * Keil (MicroLIB) fputc'yi, GCC tabanli ortamlar (CubeIDE) _write'i kullanir. */
int fputc(int ch, FILE *f) {
    (void)f;
    if (ch == '\n') uart1_putc('\r');
    uart1_putc((char)ch);
    return ch;
}

int _write(int file, char *ptr, int len) {
    (void)file;
    for (int i = 0; i < len; i++) {
        if (ptr[i] == '\n') uart1_putc('\r');
        uart1_putc(ptr[i]);
    }
    return len;
}

/* ---------- Servolar: TIM2 CH1 = PA0 (pan), CH2 = PA1 (tilt) ---------- */
/* Olculen degerler (Nano ile kalibrasyon):
 *   1000 -> 2000 us = 90 derece  =>  5 derece = 56 us   (SYS-003)
 *   Orta noktalar: pan = 1370 us, tilt = 1720 us
 *   Pan yonu ters: kucuk us = sag. Tilt: kucuk us = yukari. */
#define GRID_W      12
#define GRID_H      9
#define STEP_US     56
#define PAN_CENTER  1370
#define TILT_CENTER 1720

static void servo_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;

    /* PA0, PA1: alternatif fonksiyon push-pull, 50 MHz -> 0xB (TIM2 CH1/CH2 cikislari) */
    GPIOA->CRL &= ~((0xFu << 0) | (0xFu << 4));
    GPIOA->CRL |=  ((0xBu << 0) | (0xBu << 4));

    /* TIM2 saati: APB1 36 MHz, APB1 bolucusu 2 oldugu icin timer saati x2 = 72 MHz */
    TIM2->PSC = 72 - 1;          /* 72 MHz / 72 = 1 MHz  -> 1 sayac adimi = 1 us */
    TIM2->ARR = 20000 - 1;       /* 20000 us = 20 ms periyot -> 50 Hz (SYS-002) */

    /* CH1 ve CH2: PWM mod 1 (OCxM = 110) + on yukleme (OCxPE)
     * PWM mod 1: sayac < CCRx iken cikis HIGH -> darbe genisligi = CCRx us */
    TIM2->CCMR1 = (6u << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE
                | (6u << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE;
    TIM2->CCER  = TIM_CCER_CC1E | TIM_CCER_CC2E;   /* iki kanalin cikisini ac */

    TIM2->CCR1 = PAN_CENTER;     /* baslangic: orta nokta */
    TIM2->CCR2 = TILT_CENTER;

    TIM2->EGR = TIM_EGR_UG;      /* ayarlari hemen yukle */
    TIM2->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;        /* sayaci baslat */
}

/* Sutun x (0 = sol, 11 = sag) -> pan darbe genisligi. Pan ters oldugu icin eksi.
 * 1370 - (x - 5.5) * 56  =  1370 - (2x - 11) * 28  (tam sayi aritmetigi) */
static uint16_t pan_us(int x)  { return (uint16_t)(PAN_CENTER - (2 * x - (GRID_W - 1)) * (STEP_US / 2)); }
/* Satir y (0 = ust, 8 = alt) -> tilt darbe genisligi */
static uint16_t tilt_us(int y) { return (uint16_t)(TILT_CENTER + (y - (GRID_H - 1) / 2) * STEP_US); }

static void servo_set(uint16_t pan, uint16_t tilt) {
    TIM2->CCR1 = pan;            /* yeni deger bir sonraki 20 ms periyodun basinda gecerli olur */
    TIM2->CCR2 = tilt;
}

/* ---------- Lazer: PB12 ---------- */
static void laser_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    GPIOB->CRH &= ~(0xFu << 16);                 /* PB12 ayar bitleri */
    GPIOB->CRH |=  (0x2u << 16);                 /* cikis push-pull 2 MHz */
    GPIOB->BRR = (1u << 12);                     /* kapali */
}
static void laser(int on) { if (on) GPIOB->BSRR = (1u << 12); else GPIOB->BRR = (1u << 12); }

/* ---------- I2C1: PB6 = SCL, PB7 = SDA, 100 kHz (SYS-001) ---------- */
#define MLX_ADDR      0x5A       /* MLX90614 varsayilan 7 bit adresi */
#define MLX_TA        0x06       /* RAM: ortam sicakligi */
#define MLX_TOBJ1     0x07       /* RAM: nesne sicakligi */
#define I2C_TIMEOUT   10         /* her bekleme icin en fazla 10 ms */

static void i2c1_pins_af(void) {
    /* PB6, PB7: alternatif fonksiyon open-drain, 50 MHz -> MODE=11, CNF=11 -> 0xF
     * Open-drain: I2C hatti sadece 0'a cekilir, 1'i modulun pull-up direncleri saglar */
    GPIOB->CRL &= ~((0xFu << 24) | (0xFu << 28));
    GPIOB->CRL |=  ((0xFu << 24) | (0xFu << 28));
}

/* Hat kilitlenirse (BUSY takili kalirsa): SCL'yi elle 9 kez saydirip sensorun
 * yarim kalan islemini bitirmesini sagliyoruz, sonra STOP uretip I2C'yi sifirliyoruz. */
static void i2c1_bus_recover(void) {
    I2C1->CR1 &= ~I2C_CR1_PE;
    GPIOB->CRL &= ~((0xFu << 24) | (0xFu << 28));
    GPIOB->CRL |=  ((0x6u << 24) | (0x6u << 28));    /* genel amacli cikis, open-drain, 2 MHz */
    GPIOB->BSRR = (1u << 6) | (1u << 7);              /* SCL = SDA = 1 */
    for (int i = 0; i < 9; i++) {                     /* 9 saat darbesi */
        GPIOB->BRR = (1u << 6);  for (volatile int d = 0; d < 200; d++) { }
        GPIOB->BSRR = (1u << 6); for (volatile int d = 0; d < 200; d++) { }
    }
    GPIOB->BRR = (1u << 7);  for (volatile int d = 0; d < 200; d++) { }   /* STOP: SCL=1 iken SDA 0 -> 1 */
    GPIOB->BSRR = (1u << 7); for (volatile int d = 0; d < 200; d++) { }
    i2c1_pins_af();
    I2C1->CR1 |= I2C_CR1_SWRST;                       /* I2C birimini yazilimla sifirla */
    I2C1->CR1 &= ~I2C_CR1_SWRST;
}

static void i2c1_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    i2c1_bus_recover();                  /* hat temiz baslasin ve birim sifirlansin */

    I2C1->CR2   = 36;                    /* APB1 saati = 36 MHz (FREQ alani MHz cinsinden) */
    I2C1->CCR   = 180;                   /* standart mod: 36 MHz / (2 x 100 kHz) = 180 -> SCL 100 kHz */
    I2C1->TRISE = 37;                    /* en fazla yukselme suresi 1000 ns: 36 MHz x 1 us + 1 = 37 */
    I2C1->CR1   = I2C_CR1_PE;            /* I2C'yi ac */
}

/* Bir bayrak 1 olana kadar bekle; zaman asiminda 0 dondur */
static int i2c_wait(volatile uint32_t *reg, uint32_t mask) {
    uint32_t t0 = millis();
    while (!(*reg & mask)) {
        if (millis() - t0 > I2C_TIMEOUT) return 0;
        if (I2C1->SR1 & I2C_SR1_AF) return 0;    /* sensor ACK vermedi (bagli degil) */
    }
    return 1;
}

/* MLX90614'un kullandigi CRC-8 (polinom x^8 + x^2 + x + 1 = 0x07) ile PEC kontrolu */
static uint8_t crc8(uint8_t crc, uint8_t data) {
    crc ^= data;
    for (int i = 0; i < 8; i++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    return crc;
}

/* MLX90614'ten bir register oku: [START, adres+W, komut, RESTART, adres+R, LSB, MSB, PEC, STOP]
 * Basarili: 1 ve *out = 16 bit ham deger. Basarisiz: 0. */
static int mlx_read_reg(uint8_t cmd, uint16_t *out) {
    uint8_t lsb, msb, pec;
    volatile uint32_t tmp;

    if (I2C1->SR2 & I2C_SR2_BUSY) { i2c1_bus_recover(); i2c1_init(); }
    I2C1->SR1 = 0;                                    /* eski hata bayraklarini temizle */
    I2C1->CR1 |= I2C_CR1_ACK;

    I2C1->CR1 |= I2C_CR1_START;                       /* 1) START */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_SB)) goto fail;
    I2C1->DR = (uint8_t)(MLX_ADDR << 1);              /* 2) adres + yazma */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_ADDR)) goto fail;
    tmp = I2C1->SR2; (void)tmp;                       /*    ADDR bayragi SR1 + SR2 okununca temizlenir */
    I2C1->DR = cmd;                                   /* 3) komut (okunacak register) */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_BTF)) goto fail;

    I2C1->CR1 |= I2C_CR1_START;                       /* 4) tekrarlanan START */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_SB)) goto fail;
    I2C1->DR = (uint8_t)((MLX_ADDR << 1) | 1);        /* 5) adres + okuma */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_ADDR)) goto fail;
    tmp = I2C1->SR2; (void)tmp;

    /* 6) 3 byte okuma (RM0008, N=3 yontemi):
     *    byte1 DR'de, byte2 kaydiricida bekleyince (BTF) ACK'yi kapat, byte1'i oku;
     *    tekrar BTF olunca STOP ver, byte2 ve byte3'u oku. */
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_BTF)) goto fail;
    I2C1->CR1 &= ~I2C_CR1_ACK;
    lsb = (uint8_t)I2C1->DR;
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_BTF)) goto fail;
    I2C1->CR1 |= I2C_CR1_STOP;
    msb = (uint8_t)I2C1->DR;
    if (!i2c_wait(&I2C1->SR1, I2C_SR1_RXNE)) goto fail;
    pec = (uint8_t)I2C1->DR;

    /* PEC: gonderilen ve alinan butun byte'larin CRC-8'i */
    uint8_t c = 0;
    c = crc8(c, (uint8_t)(MLX_ADDR << 1));
    c = crc8(c, cmd);
    c = crc8(c, (uint8_t)((MLX_ADDR << 1) | 1));
    c = crc8(c, lsb);
    c = crc8(c, msb);
    if (c != pec) return 0;                           /* veri bozuk geldi */
    if (msb & 0x80) return 0;                         /* sensorun hata biti */

    *out = (uint16_t)((msb << 8) | lsb);
    return 1;

fail:
    I2C1->CR1 |= I2C_CR1_STOP;                        /* hatti serbest birak */
    return 0;
}

/* Ham deger -> santigrad x 100 (ornek: 2345 = 23.45 C). Ham x 0.02 K - 273.15 */
static int32_t mlx_raw_to_centi_c(uint16_t raw) { return (int32_t)raw * 2 - 27315; }

static int mlx_read_centi(uint8_t cmd, int32_t *centi) {
    uint16_t raw;
    for (int attempt = 0; attempt < 3; attempt++) {  /* bozuk okumada 3 kez dene */
        if (mlx_read_reg(cmd, &raw)) { *centi = mlx_raw_to_centi_c(raw); return 1; }
    }
    return 0;
}


/* ---------- Renk paleti: 0 (soguk, mavi) -> 255 (sicak, sari) ---------- */
/* Duraklar: koyu mavi -> mavi -> mor -> kirmizi -> sari (oneri PDF'indeki ile ayni) */
static uint16_t palette(uint8_t v) {
    static const uint8_t st[5][3] = {{0,0,128},{0,90,255},{170,0,170},{255,40,0},{255,230,0}};
    int seg = v / 64;                    /* 4 bolum, her biri 64 adim */
    if (seg > 3) seg = 3;
    int t = v - seg * 64;                /* bolum icindeki konum 0..63 */
    int r = st[seg][0] + (st[seg+1][0] - st[seg][0]) * t / 63;
    int g = st[seg][1] + (st[seg+1][1] - st[seg][1]) * t / 63;
    int b = st[seg][2] + (st[seg+1][2] - st[seg][2]) * t / 63;
    return RGB565(r, g, b);
}

/* centi (C x 100) -> "23.4C" gibi metin */
static void temp_str(char *buf, int32_t centi) {
    int32_t d = (centi >= 0) ? (centi + 5) / 10 : (centi - 5) / 10;
    const char *sign = "";
    if (d < 0) { sign = "-"; d = -d; }
    sprintf(buf, "%s%ld.%ldC", sign, (long)(d / 10), (long)(d % 10));
}

/* ---------- Buzzer: TIM3 CH3 = PB0, 2 kHz (SYS-010) ---------- */
static void buzzer_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    GPIOB->CRL &= ~(0xFu << 0);
    GPIOB->CRL |=  (0xBu << 0);                  /* PB0: alternatif fonksiyon push-pull (TIM3 CH3) */
    TIM3->PSC  = 72 - 1;                         /* 72 MHz / 72 = 1 MHz */
    TIM3->ARR  = 500 - 1;                        /* 500 us periyot -> 2 kHz */
    TIM3->CCR3 = 250;                            /* %50 doluluk orani */
    TIM3->CCMR2 = (6u << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE;   /* PWM mod 1 */
    TIM3->CCER = 0;                              /* baslangicta cikis kapali (sessiz) */
    TIM3->EGR = TIM_EGR_UG;
    TIM3->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
}
static void buzzer(int on) {
    if (on) TIM3->CCER |= TIM_CCER_CC3E; else TIM3->CCER &= ~TIM_CCER_CC3E;
}

/* ---------- Test pinleri (osiloskop icin): PB8, PB9, PB15 ---------- */
#define TP1_HIGH() (GPIOB->BSRR = (1u << 8))      /* tarama suruyor */
#define TP1_LOW()  (GPIOB->BRR  = (1u << 8))
#define TP2_HIGH() (GPIOB->BSRR = (1u << 9))      /* ekran ciziliyor */
#define TP2_LOW()  (GPIOB->BRR  = (1u << 9))
#define TP3_HIGH() (GPIOB->BSRR = (1u << 15))     /* alarm durumu */
#define TP3_LOW()  (GPIOB->BRR  = (1u << 15))
static void testpins_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    GPIOB->CRH &= ~((0xFu << 0) | (0xFu << 4) | (0xFu << 28));
    GPIOB->CRH |=  ((0x3u << 0) | (0x3u << 4) | (0x3u << 28));     /* cikis push-pull 50 MHz */
    TP1_LOW(); TP2_LOW(); TP3_LOW();
}

/* ---------- Sistem durumu ---------- */
enum { ST_MONITOR, ST_WARNING, ST_ALARM };
static volatile int sys_state = ST_MONITOR;
static volatile uint32_t btn_last = 0;
static volatile int screen_dirty = 0;            /* buton durumu degistirdi, alt seridi yeniden ciz */
static volatile int view_raw = 0;                /* 0: ana ekran, 1: ham deger ekrani */
static volatile int view_dirty = 0;              /* ekran degisti, bastan ciz */
static volatile uint32_t btn2_last = 0;

/* ---------- Buton 1: PB13 (alarm susturma, SYS-010), Buton 2: PB14 (ekran degistirme) ----------
 * Ikisi de EXTI, dahili pull-up, dusen kenar */
static void button_init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    GPIOB->CRH &= ~(0xFu << 20);
    GPIOB->CRH |=  (0x8u << 20);                 /* PB13: giris, pull-up/pull-down */
    GPIOB->BSRR = (1u << 13);                    /* ODR = 1 -> pull-up */
    AFIO->EXTICR[3] &= ~AFIO_EXTICR4_EXTI13;
    AFIO->EXTICR[3] |=  AFIO_EXTICR4_EXTI13_PB;  /* EXTI13 hattini PB13'e bagla */
    EXTI->FTSR |= EXTI_FTSR_TR13;                /* dusen kenar: butona basilinca (LOW) */
    EXTI->IMR  |= EXTI_IMR_MR13;                 /* kesmeyi ac */

    GPIOB->CRH &= ~(0xFu << 24);
    GPIOB->CRH |=  (0x8u << 24);                 /* PB14: giris, pull-up */
    GPIOB->BSRR = (1u << 14);
    AFIO->EXTICR[3] &= ~AFIO_EXTICR4_EXTI14;
    AFIO->EXTICR[3] |=  AFIO_EXTICR4_EXTI14_PB;
    EXTI->FTSR |= EXTI_FTSR_TR14;
    EXTI->IMR  |= EXTI_IMR_MR14;
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

static uint16_t prev_hot[9];                     /* onceki taramadaki sicak hucreler (bit maskesi) */

/* Gurultuye dayanikli buton okuma:
 * EXTI kesmesi sadece "bir dusen kenar geldi" diye sayaci baslatir.
 * SysTick (1 ms) pin 20 ms boyunca kesintisiz LOW kalirsa basisi gercek sayar.
 * Buzzer'in urettigi kisa parazitler 20 ms surmedigi icin yok sayilir.
 * Gecikme ~20 ms oldugu icin SYS-010'daki 100 ms sinirinin icinde kalir. */
#define BTN_CONFIRM_MS 20
static volatile uint8_t b1_cnt = 0, b2_cnt = 0;

void EXTI15_10_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR13) { EXTI->PR = EXTI_PR_PR13; if (!b1_cnt) b1_cnt = 1; }
    if (EXTI->PR & EXTI_PR_PR14) { EXTI->PR = EXTI_PR_PR14; if (!b2_cnt) b2_cnt = 1; }
}

static void button1_pressed(void) {              /* SYS-010: alarmi sustur */
    uint32_t now = ms_ticks;
    if (now - btn_last < 200) return;
    btn_last = now;
    if (sys_state == ST_ALARM) {
        buzzer(0);
        TP3_LOW();
        sys_state = ST_MONITOR;
        for (int i = 0; i < 9; i++) prev_hot[i] = 0;   /* alarm icin yeniden 2 tarama gereksin */
        screen_dirty = 1;
    }
}

static void button2_pressed(void) {              /* ekran degistir */
    uint32_t now = ms_ticks;
    if (now - btn2_last < 300) return;
    btn2_last = now;
    view_raw = !view_raw;
    view_dirty = 1;
}

static void buttons_tick(void) {
    if (b1_cnt) {
        if (GPIOB->IDR & (1u << 13)) b1_cnt = 0;                 /* HIGH'a dondu: parazitti */
        else if (++b1_cnt > BTN_CONFIRM_MS) { b1_cnt = 0; button1_pressed(); }
    }
    if (b2_cnt) {
        if (GPIOB->IDR & (1u << 14)) b2_cnt = 0;
        else if (++b2_cnt > BTN_CONFIRM_MS) { b2_cnt = 0; button2_pressed(); }
    }
}

/* ---------- Tarama ve harita ---------- */
#define SCAN_PERIOD_MS 35000                     /* SYS-004: her 35 s'de yeni tarama */
#define DWELL_MS       230                       /* her noktada servo + sensor oturma suresi (tarama ~25 s) */
#define FIRST_DWELL_MS 600                       /* ilk nokta: servo uzaktan geliyor */
#define THRESH_CENTI   5000                      /* 50.00 C esik (SYS-008, 009) */
#define MAP_X 2
#define MAP_Y 17
#define MAP_W 96                                 /* 12 hucre x 8 piksel */
#define MAP_H 72                                 /*  9 hucre x 8 piksel */

static int32_t grid[GRID_H][GRID_W];             /* santigrad x 100 */
static int32_t s_min, s_max, s_avg, s_amb;
static int hot_x, hot_y;                         /* en sicak hucre */
static int alarm_x = -1, alarm_y = -1;
static int have_map = 0;                         /* en az bir tarama tamamlandi mi */
static int hot_count = 0, prev_hot_count = 0;    /* esigi asan hucre sayisi: bu ve onceki tarama */
static uint32_t g_scan_no = 0, g_scan_ms = 0, g_gap_ms = 0;
static int live_x = -1, live_y = -1;             /* su an olculen hucre */
static int32_t live_v = 0;

/* Sabit olcek (15..60 C) ile tarama sirasinda hucre rengi */
static uint16_t live_color(int32_t c) {
    int32_t v = (c - 1500) * 255 / (6000 - 1500);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return palette((uint8_t)v);
}

static void draw_status_bar(void) {
    char buf[32], t[12];
    if (sys_state == ST_ALARM) {
        tft_fill_rect(2, 107, 156, 18, C_RED);
        sprintf(buf, "ALARM (%d,%d)", alarm_x + 1, alarm_y + 1);
        tft_text(6, 112, buf, C_WHITE, C_RED, 1);
    } else if (sys_state == ST_WARNING) {
        tft_fill_rect(2, 107, 156, 18, C_ORANGE);
        temp_str(t, s_max);
        sprintf(buf, "WARNING %s>50.0C", t);
        tft_text(6, 112, buf, C_BLACK, C_ORANGE, 1);
    } else {
        tft_fill_rect(2, 107, 156, 18, C_GRAY);
        tft_text(6, 112, "MONITORING", C_WHITE, C_GRAY, 1);
    }
}

static void draw_frame(void) {
    tft_fill_screen(C_BLACK);
    tft_text(3, 3, "MONITOR", C_WHITE, C_BLACK, 1);
    tft_fill_rect(0, 13, TFT_W, 1, C_GRAY);
    tft_fill_rect(MAP_X, MAP_Y, MAP_W, MAP_H, RGB565(30, 30, 30));
    tft_fill_rect(0, 104, TFT_W, 1, C_GRAY);
    draw_status_bar();
}

static void draw_progress(int row) {             /* SYS-005: "ROW r/9" */
    char buf[12];
    sprintf(buf, "ROW %d/9 ", row);
    tft_text(106, 3, buf, C_WHITE, C_BLACK, 1);
}

static void draw_row(int y) {                    /* SYS-005: tamamlanan satiri ciz */
    for (int x = 0; x < GRID_W; x++)
        tft_fill_rect(MAP_X + x * 8, MAP_Y + y * 8, 8, 8, live_color(grid[y][x]));
}

/* SYS-006: bilinear interpolasyon ile 12x9 -> 96x72, min (mavi) .. max (sari) */
static void draw_map(void) {
    int32_t span = s_max - s_min;
    if (span < 1) span = 1;
    tft_window(MAP_X, MAP_Y, MAP_X + MAP_W - 1, MAP_Y + MAP_H - 1);
    for (int py = 0; py < MAP_H; py++) {
        int fy = py * (GRID_H - 1);              /* hucre konumu x (MAP_H-1) */
        int y0 = fy / (MAP_H - 1), ay = fy % (MAP_H - 1);
        int y1 = (y0 < GRID_H - 1) ? y0 + 1 : y0;
        for (int px = 0; px < MAP_W; px++) {
            int fx = px * (GRID_W - 1);
            int x0 = fx / (MAP_W - 1), ax = fx % (MAP_W - 1);
            int x1 = (x0 < GRID_W - 1) ? x0 + 1 : x0;
            /* iki yonde dogrusal agirlikli ortalama */
            int32_t top = grid[y0][x0] * (MAP_W - 1 - ax) + grid[y0][x1] * ax;
            int32_t bot = grid[y1][x0] * (MAP_W - 1 - ax) + grid[y1][x1] * ax;
            int32_t v = (top * (MAP_H - 1 - ay) + bot * ay) / ((MAP_W - 1) * (MAP_H - 1));
            int32_t idx = (v - s_min) * 255 / span;
            if (idx < 0) idx = 0;
            if (idx > 255) idx = 255;
            tft_push_pixel(palette((uint8_t)idx));
        }
    }
    tft_push_end();

    /* en sicak noktayi + isaretiyle goster */
    int cx = MAP_X + hot_x * (MAP_W - 1) / (GRID_W - 1);
    int cy = MAP_Y + hot_y * (MAP_H - 1) / (GRID_H - 1);
    tft_fill_rect(cx - 4, cy, 9, 1, C_WHITE);
    tft_fill_rect(cx, cy - 4, 1, 9, C_WHITE);

    /* SYS-010: alarmdaki sicak hucreyi cerceveyle vurgula (hucre merkezi etrafinda 11x11) */
    if (sys_state == ST_ALARM && alarm_x >= 0) {
        int ax = MAP_X + alarm_x * (MAP_W - 1) / (GRID_W - 1);
        int ay = MAP_Y + alarm_y * (MAP_H - 1) / (GRID_H - 1);
        tft_rect(ax - 5, ay - 5, 11, 11, C_RED);
        tft_rect(ax - 6, ay - 6, 13, 13, C_WHITE);
    }
}

static void draw_stats(void) {                   /* SYS-007 */
    char t[12];
    const char *lbl[4] = {"MAX", "MIN", "AVG", "AMB"};
    int32_t val[4] = {s_max, s_min, s_avg, s_amb};
    for (int i = 0; i < 4; i++) {
        tft_text(102, 18 + i * 21, lbl[i], C_WHITE, C_BLACK, 1);
        temp_str(t, val[i]);
        tft_fill_rect(102, 27 + i * 21, 56, 8, C_BLACK);
        tft_text(102, 27 + i * 21, t, C_YELLOW, C_BLACK, 1);
    }
    /* renk olcegi cubugu, min ve max etiketli (SYS-006) */
    for (int i = 0; i < 100; i++) tft_fill_rect(30 + i, 93, 1, 7, palette((uint8_t)(i * 255 / 99)));
    temp_str(t, s_min); tft_fill_rect(0, 93, 29, 8, C_BLACK); tft_text(0, 93, t, C_WHITE, C_BLACK, 1);
    temp_str(t, s_max); tft_fill_rect(131, 93, 29, 8, C_BLACK); tft_text(131, 93, t, C_WHITE, C_BLACK, 1);
}

/* Tarama bitince: istatistikler ve uyari / alarm karari (SYS-007..009) */
static void evaluate_scan(void) {
    int64_t sum = 0;
    s_min = 1000000; s_max = -1000000;
    uint16_t hot[GRID_H];
    for (int y = 0; y < GRID_H; y++) {
        hot[y] = 0;
        for (int x = 0; x < GRID_W; x++) {
            int32_t v = grid[y][x];
            sum += v;
            if (v < s_min) s_min = v;
            if (v > s_max) { s_max = v; hot_x = x; hot_y = y; }
            if (v > THRESH_CENTI) hot[y] |= (uint16_t)(1u << x);
        }
    }
    s_avg = (int32_t)(sum / (GRID_W * GRID_H));

    int any_hot = 0, match_x = -1, match_y = -1;
    for (int y = 0; y < GRID_H; y++) {
        if (hot[y]) any_hot = 1;
        for (int x = 0; x < GRID_W && match_x < 0; x++) {
            if (!(hot[y] & (1u << x))) continue;
            /* onceki taramada +/-1 hucre icinde sicak nokta var mi? */
            for (int dy = -1; dy <= 1 && match_x < 0; dy++) {
                int yy = y + dy;
                if (yy < 0 || yy >= GRID_H) continue;
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx;
                    if (xx < 0 || xx >= GRID_W) continue;
                    if (prev_hot[yy] & (1u << xx)) { match_x = x; match_y = y; break; }
                }
            }
        }
    }

    __disable_irq();                             /* buton kesmesiyle cakismasin */
    if (sys_state != ST_ALARM) {
        if (match_x >= 0) {                      /* SYS-009: iki ardisik taramada ayni bolgede */
            sys_state = ST_ALARM;
            alarm_x = match_x; alarm_y = match_y;
            TP3_HIGH();
        } else if (any_hot) {
            sys_state = ST_WARNING;              /* SYS-008: tek taramada, ses yok */
        } else {
            sys_state = ST_MONITOR;
        }
    } else if (any_hot && s_max > THRESH_CENTI) {
        alarm_x = hot_x; alarm_y = hot_y;        /* alarm suruyor: vurguyu en sicak hucreye tasi */
    }
    prev_hot_count = hot_count;
    hot_count = 0;
    for (int y = 0; y < GRID_H; y++) {
        prev_hot[y] = hot[y];
        for (int x = 0; x < GRID_W; x++) if (hot[y] & (1u << x)) hot_count++;
    }
    __enable_irq();
}

/* ---------- Ham deger ekrani (RAW DATA) ----------
 * Demoda esik testlerini (SYS-008, 009) ham sicakliklarla gostermek icin. */
static const char *state_name(int st) {
    return st == ST_ALARM ? "ALARM" : st == ST_WARNING ? "WARNING" : "MONITORING";
}

static void raw_live(void) {                     /* su an olculen hucre ve ham deger */
    char buf[64], t[16];
    temp_str(t, live_v);
    if (live_x >= 0) sprintf(buf, "LIVE (%d,%d) %s     ", live_x + 1, live_y + 1, t);
    else sprintf(buf, "LIVE -                ");
    tft_text(2, 98, buf, C_WHITE, C_BLACK, 1);
}

static void draw_raw(void) {
    char buf[64], t[16], t2[16];
    tft_fill_screen(C_BLACK);
    tft_text(2, 2, "RAW DATA", C_YELLOW, C_BLACK, 1);
    sprintf(buf, "SCAN %lu", (unsigned long)g_scan_no);
    tft_text(100, 2, buf, C_WHITE, C_BLACK, 1);
    tft_fill_rect(0, 11, TFT_W, 1, C_GRAY);

    uint16_t sc = (sys_state == ST_ALARM) ? C_RED : (sys_state == ST_WARNING) ? C_ORANGE : C_GREEN;
    sprintf(buf, "STATE: %s", state_name(sys_state));
    tft_text(2, 15, buf, sc, C_BLACK, 1);
    temp_str(t, THRESH_CENTI); temp_str(t2, s_amb);
    sprintf(buf, "THR %s  AMB %s", t, t2);
    tft_text(2, 25, buf, C_WHITE, C_BLACK, 1);

    tft_text(2, 37, "HOTTEST (x,y):", C_WHITE, C_BLACK, 1);
    if (have_map) {
        /* en sicak 5 hucreyi sec (basit secme yontemi) */
        uint8_t used[GRID_H][GRID_W] = {{0}};
        for (int n = 0; n < 5; n++) {
            int bx = -1, by = -1; int32_t bv = -1000000;
            for (int y = 0; y < GRID_H; y++)
                for (int x = 0; x < GRID_W; x++)
                    if (!used[y][x] && grid[y][x] > bv) { bv = grid[y][x]; bx = x; by = y; }
            used[by][bx] = 1;
            temp_str(t, bv);
            sprintf(buf, "%d (%2d,%d) %7s %s", n + 1, bx + 1, by + 1, t, bv > THRESH_CENTI ? ">THR" : "");
            tft_text(2, 47 + n * 10, buf, bv > THRESH_CENTI ? C_ORANGE : C_WHITE, C_BLACK, 1);
        }
    } else {
        tft_text(2, 47, "(tarama bekleniyor)", C_GRAY, C_BLACK, 1);
    }

    raw_live();
    sprintf(buf, "SCAN %lums GAP %lums", (unsigned long)g_scan_ms, (unsigned long)g_gap_ms);
    tft_text(2, 108, buf, C_WHITE, C_BLACK, 1);
    sprintf(buf, "HOT NOW %d  PREV %d", hot_count, prev_hot_count);
    tft_text(2, 118, buf, C_WHITE, C_BLACK, 1);
}

static void print_grid(void) {
    char t[12];
    for (int y = 0; y < GRID_H; y++) {
        for (int x = 0; x < GRID_W; x++) { temp_str(t, grid[y][x]); printf("%7s", t); }
        printf("\n");
    }
}

int main(void) {
    clock_init_72mhz();
    SysTick_Config(72000);                       /* her 1 ms kesme */
    led_init();
    uart1_init();
    testpins_init();
    servo_init();
    laser_init();
    buzzer_init();

#ifdef BUZZER_TEST
    /* Sadece buzzer testi: 2 kHz, 0.5 s acik / 0.5 s kapali, LED de birlikte yanip soner */
    printf("\nBUZZER TEST: 2 kHz, 0.5 s acik / kapali\n");
    while (1) {
        buzzer(1); GPIOC->BRR = (1u << 13);  printf("ACIK\n");   delay_ms(500);
        buzzer(0); GPIOC->BSRR = (1u << 13); printf("KAPALI\n"); delay_ms(500);
    }
#endif

    i2c1_init();
    tft_init();
    tft_fill_screen(C_BLACK);

    printf("\nEEE212 Thermal Monitor - Asama 4-6\n");

    /* SYS-001: en fazla 500 ms sensoru dene, cevap yoksa SENSOR ERROR */
    int32_t tmp;
    int sensor_ok = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 500) {
        if (mlx_read_centi(MLX_TA, &tmp)) { sensor_ok = 1; break; }
        delay_ms(20);
    }
    if (!sensor_ok) {
        TP2_HIGH();
        tft_fill_rect(4, 52, 152, 24, C_RED);
        tft_text(10, 56, "SENSOR ERROR", C_WHITE, C_RED, 2);
        TP2_LOW();                               /* TP2'nin dusen kenari = mesaj ekranda */
        printf("SENSOR ERROR (%lu ms)\n", (unsigned long)(millis() - t0));
        while (1) { led_toggle(); delay_ms(100); }
    }
    printf("Sensor OK (%lu ms)\n", (unsigned long)(millis() - t0));

    button_init();
    draw_frame();

    /* Tarama durum makinesi: delay kullanmadan, millis() ile ilerler */
    enum { SC_IDLE, SC_SETTLE } sc = SC_IDLE;
    int pt = 0;                                  /* 0..107: zigzag sirasindaki nokta */
    uint32_t t_next_scan = millis() + 1000;      /* ilk tarama 1 s sonra */
    uint32_t t_scan_start = 0, t_prev_start = 0, t_point = 0, dwell = 0;
    uint32_t scan_no = 0, row_draw_max = 0;
    uint32_t t_beep = 0, read_errors = 0;
    int pointing = 0;                            /* bonus: lazer sicak hucreyi gosteriyor mu */
    uint32_t t_blink = 0;
    int32_t last_good = 2000;

    while (1) {
        uint32_t now = millis();

        if (sc == SC_IDLE && (int32_t)(now - t_next_scan) >= 0) {
            /* ---- yeni tarama basliyor (SYS-004) ---- */
            pointing = 0;                        /* isaretlemeyi birak, taramaya gec */
            t_prev_start = t_scan_start;
            t_scan_start = now;
            t_next_scan += SCAN_PERIOD_MS;       /* sabit periyot: kaymayi onler */
            scan_no++;
            TP1_HIGH();
            laser(1);
            pt = 0; row_draw_max = 0;
            servo_set(pan_us(0), tilt_us(0));    /* sol ust kose */
            t_point = now; dwell = FIRST_DWELL_MS;
            sc = SC_SETTLE;
            if (!view_raw) draw_progress(1);
        }

        if (sc == SC_SETTLE && now - t_point >= dwell) {
            int y = pt / GRID_W, k = pt % GRID_W;
            int x = (y % 2 == 0) ? k : (GRID_W - 1 - k);    /* zigzag (SYS-003) */
            int32_t v;
            if (mlx_read_centi(MLX_TOBJ1, &v)) last_good = v;
            else { v = last_good; read_errors++; }      /* okunamazsa son gecerli deger */
            grid[y][x] = v;
            pt++;
            live_x = x; live_y = y; live_v = v;
            if (view_raw) raw_live();

            if (k == GRID_W - 1) {               /* satir bitti */
                uint32_t td = millis();
                TP2_HIGH();
                if (!view_raw) {
                    draw_row(y);                 /* SYS-005: <= 0.5 s */
                    draw_progress(y + 2 <= GRID_H ? y + 2 : GRID_H);
                }
                TP2_LOW();
                td = millis() - td;
                if (td > row_draw_max) row_draw_max = td;
            }

            if (pt >= GRID_W * GRID_H) {         /* ---- tarama bitti ---- */
                TP1_LOW();
                laser(0);
                uint32_t t_end = millis();
                if (!mlx_read_centi(MLX_TA, &s_amb)) s_amb = 0;
                evaluate_scan();
                have_map = 1;
                g_scan_no = scan_no;
                g_scan_ms = t_end - t_scan_start;
                g_gap_ms = (scan_no > 1) ? t_scan_start - t_prev_start : 0;
                TP2_HIGH();
                if (!view_raw) {
                    draw_map();                  /* SYS-006: <= 1 s */
                    draw_stats();
                    draw_status_bar();
                    char b2[12]; sprintf(b2, "SCAN %lu  ", (unsigned long)scan_no);
                    tft_text(106, 3, b2, C_WHITE, C_BLACK, 1);
                } else {
                    draw_raw();
                }
                TP2_LOW();
                uint32_t t_map = millis() - t_end;
                servo_set(PAN_CENTER, TILT_CENTER);
                sc = SC_IDLE;

                printf("\n--- SCAN %lu ---\n", (unsigned long)scan_no);
                printf("Tarama suresi: %lu ms | Aralik: %lu ms | Satir cizim max: %lu ms | Harita cizim: %lu ms\n",
                       (unsigned long)(t_end - t_scan_start),
                       (unsigned long)(scan_no > 1 ? t_scan_start - t_prev_start : 0),
                       (unsigned long)row_draw_max, (unsigned long)t_map);
                print_grid();
                printf("Okuma hatasi (toplam): %lu\n", (unsigned long)read_errors);
                /* PC arayuzu icin tek satirlik veri: DATA,tarama_no,durum,ortam,108 hucre (C x 100) */
                printf("DATA,%lu,%d,%ld", (unsigned long)scan_no, sys_state, (long)s_amb);
                for (int yy = 0; yy < GRID_H; yy++)
                    for (int xx = 0; xx < GRID_W; xx++) printf(",%ld", (long)grid[yy][xx]);
                printf("\n");
                printf("Durum: %s\n", sys_state == ST_ALARM ? "ALARM" : sys_state == ST_WARNING ? "WARNING" : "MONITORING");
            } else {
                int ny = pt / GRID_W, nk = pt % GRID_W;
                int nx = (ny % 2 == 0) ? nk : (GRID_W - 1 - nk);
                servo_set(pan_us(nx), tilt_us(ny));
                t_point = millis(); dwell = DWELL_MS;
            }
        }

        /* ---- Bonus: lazerle isaretleme (sadece taramalar arasindaki boslukta) ---- */
        if (sc == SC_IDLE) {
            if (sys_state == ST_ALARM && alarm_x >= 0) {
                if (!pointing) {
                    servo_set(pan_us(alarm_x), tilt_us(alarm_y));   /* sicak hucreye don */
                    pointing = 1;
                    t_blink = now;
                    printf("Lazer isaretliyor: (%d,%d)\n", alarm_x + 1, alarm_y + 1);
                }
                if (now - t_blink >= 125) {      /* 4 Hz yanip sonme */
                    t_blink = now;
                    laser(((now / 125) % 2) == 0);
                }
            } else if (pointing) {               /* alarm susturuldu: lazeri kapat, ortaya don */
                pointing = 0;
                laser(0);
                servo_set(PAN_CENTER, TILT_CENTER);
            }
        }

        /* Alarm sesi: 2 kHz, 0.5 s acik / 0.5 s kapali (SYS-010) */
        __disable_irq();                         /* buton kesmesi araya girip sesi geri acmasin */
        if (sys_state == ST_ALARM && now - t_beep >= 500) {
            t_beep = now;
            buzzer(((now / 500) % 2) == 0);
        }
        __enable_irq();

        /* Buton alarmi susturduysa alt seridi guncelle */
        if (screen_dirty) {
            screen_dirty = 0;
            if (view_raw) draw_raw(); else draw_status_bar();
            printf("Alarm susturuldu -> MONITORING\n");
        }

        /* Buton 2: ekrani degistir */
        if (view_dirty) {
            view_dirty = 0;
            if (view_raw) {
                draw_raw();
            } else {
                draw_frame();
                if (have_map) {
                    draw_map(); draw_stats(); draw_status_bar();
                    char b3[12]; sprintf(b3, "SCAN %lu  ", (unsigned long)g_scan_no);
                    tft_text(106, 3, b3, C_WHITE, C_BLACK, 1);
                }
                if (sc == SC_SETTLE) {           /* tarama suruyorsa biten satirlari ciz */
                    for (int r = 0; r < pt / GRID_W; r++) draw_row(r);
                    draw_progress(pt / GRID_W + 1);
                }
            }
        }
    }
}
