/**
 * flash_swl — STM32F103 Wokwi Platform Layer
 *
 * Provides the 6 test_platform_*() callbacks using:
 *   - USART1 (PA9) for output → Wokwi $serialMonitor
 *   - PC13 LED for pass/fail indication
 *   - RAM buffer for mock flash
 */
#include <stdint.h>
#include <string.h>
#include "../tests/test_suite.h"

/* ====================================================================
 * STM32F103 Register Definitions
 * ==================================================================== */
#define RCC_BASE         0x40021000U
#define RCC_CFGR         (*(volatile uint32_t *)(RCC_BASE + 0x04U))
#define RCC_APB2ENR      (*(volatile uint32_t *)(RCC_BASE + 0x18U))
#define RCC_APB2ENR_IOPAEN    (1 << 2)
#define RCC_APB2ENR_IOPCEN    (1 << 4)
#define RCC_APB2ENR_USART1EN  (1 << 14)

typedef struct {
    volatile uint32_t CRL, CRH, IDR, ODR, BSRR, BRR, LCKR;
} GPIO_TypeDef;

#define GPIOA_BASE  0x40010800U
#define GPIOC_BASE  0x40011000U
#define GPIOA       ((GPIO_TypeDef *)GPIOA_BASE)
#define GPIOC       ((GPIO_TypeDef *)GPIOC_BASE)

typedef struct {
    volatile uint32_t SR, DR, BRR, CR1, CR2, CR3, GTPR;
} USART_TypeDef;

#define USART1_BASE  0x40013800U
#define USART1       ((USART_TypeDef *)USART1_BASE)
#define USART_SR_TXE (1 << 7)
#define USART_CR1_TE (1 << 3)
#define USART_CR1_UE (1 << 13)

#define LED_PIN 13

/* ====================================================================
 * USART1 Output
 * ==================================================================== */
static void usart1_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN | RCC_APB2ENR_IOPCEN;
    for (volatile int i = 0; i < 100; i++) __asm__("nop");

    /* PA9 = AF push-pull 2MHz */
    GPIOA->CRH &= ~(0xFU << 4);
    GPIOA->CRH |=  (0xBU << 4);
    /* PA10 = input floating */
    GPIOA->CRH &= ~(0xFU << 8);
    GPIOA->CRH |=  (0x4U << 8);

    /* 115200 @ 8MHz HSI */
    USART1->BRR  = 0x45;
    USART1->CR1 |= USART_CR1_TE;
    USART1->CR1 |= USART_CR1_UE;
}

static void usart1_putc(char c)
{
    volatile int timeout = 1000000;
    while (!(USART1->SR & USART_SR_TXE) && --timeout > 0);
    USART1->DR = (uint8_t)c;
}

/* ====================================================================
 * LED (PC13, active low)
 * ==================================================================== */
static void led_init(void)
{
    GPIOC->CRH &= ~(0xFU << 20);
    GPIOC->CRH |=  (0x3U << 20);
    GPIOC->BSRR = (1U << (LED_PIN + 16));
}

static void led_on(void)  { GPIOC->BRR  = (1U << LED_PIN); }
static void led_off(void) { GPIOC->BSRR = (1U << LED_PIN); }

/* ====================================================================
 * Mock Flash Driver (16KB RAM)
 * ==================================================================== */
#define MOCK_SIZE (FLASH_SECTOR_SIZE * 4)
static uint8_t mock_flash[MOCK_SIZE] __attribute__((aligned(4)));

static int mock_write(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        uint32_t a = adr + i;
        if (a >= MOCK_SIZE) return -1;
        if ((mock_flash[a] & pdata[i]) != pdata[i]) return -1;
        mock_flash[a] = pdata[i];
    }
    return 0;
}

static int mock_read(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        uint32_t a = adr + i;
        if (a >= MOCK_SIZE) return -1;
        pdata[i] = mock_flash[a];
    }
    return 0;
}

static int mock_erase(uint32_t adr)
{
    uint32_t base = (adr / FLASH_SECTOR_SIZE) * FLASH_SECTOR_SIZE;
    if (base >= MOCK_SIZE) return -1;
    memset(&mock_flash[base], 0xFF, FLASH_SECTOR_SIZE);
    return 0;
}

/* ====================================================================
 * Platform Callback Implementations
 * ==================================================================== */

void test_platform_init(void)
{
    /* Explicit clock: HSI 8MHz, no prescalers */
    RCC_CFGR = 0x00000000;
    usart1_init();
    led_init();
    /* Startup blink — 3 fast flashes */
    for (int k = 0; k < 3; k++) {
        led_on();
        for (volatile int i = 0; i < 100000; i++);
        led_off();
        for (volatile int i = 0; i < 100000; i++);
    }
}

void test_platform_puts(const char *s)
{
    while (*s) usart1_putc(*s++);
}

void test_platform_print_dec(uint32_t val)
{
    char buf[12];
    int i = 0;
    if (val == 0) { usart1_putc('0'); return; }
    while (val) { buf[i++] = '0' + (val % 10); val /= 10; }
    while (i--) usart1_putc(buf[i]);
}

void test_platform_println(const char *s)
{
    test_platform_puts(s);
    test_platform_puts("\r\n");
}

flash_drive_t test_platform_get_flash_driver(void)
{
    flash_drive_t drv = {
        .flash_page_write        = mock_write,
        .flash_page_read         = mock_read,
        .flash_page_erase_sector = mock_erase,
    };
    return drv;
}

void test_platform_success(void)
{
    led_on();  /* LED solid on = all pass */
}

void test_platform_failure(void)
{
    /* LED fast blink = failure */
    while (1) {
        led_on();
        for (volatile int i = 0; i < 200000; i++);
        led_off();
        for (volatile int i = 0; i < 200000; i++);
    }
}
