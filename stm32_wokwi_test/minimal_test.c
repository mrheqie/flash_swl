/**
 * 最小化 USART 测试 — Blue Pill (STM32F103C8)
 * 仅输出 "Hello" 并闪烁 LED，不依赖 flash_swl
 */
#include <stdint.h>

/* RCC */
#define RCC_BASE         0x40021000U
#define RCC_CFGR         (*(volatile uint32_t *)(RCC_BASE + 0x04U))
#define RCC_APB2ENR      (*(volatile uint32_t *)(RCC_BASE + 0x18U))
#define RCC_APB2ENR_IOPAEN    (1 << 2)
#define RCC_APB2ENR_IOPCEN    (1 << 4)
#define RCC_APB2ENR_USART1EN  (1 << 14)

/* GPIO */
typedef struct {
    volatile uint32_t CRL;
    volatile uint32_t CRH;
    volatile uint32_t IDR;
    volatile uint32_t ODR;
    volatile uint32_t BSRR;
    volatile uint32_t BRR;
    volatile uint32_t LCKR;
} GPIO_TypeDef;

#define GPIOA_BASE      0x40010800U
#define GPIOC_BASE      0x40011000U
#define GPIOA           ((GPIO_TypeDef *)GPIOA_BASE)
#define GPIOC           ((GPIO_TypeDef *)GPIOC_BASE)

/* USART */
typedef struct {
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t BRR;
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t CR3;
    volatile uint32_t GTPR;
} USART_TypeDef;

#define USART1_BASE     0x40013800U
#define USART1          ((USART_TypeDef *)USART1_BASE)
#define USART_SR_TXE    (1 << 7)
#define USART_CR1_TE    (1 << 3)
#define USART_CR1_UE    (1 << 13)

static void uart_putc(char c)
{
    volatile int timeout = 500000;
    while (!(USART1->SR & USART_SR_TXE) && --timeout > 0);
    USART1->DR = (uint8_t)c;
}

static void uart_puts(const char *s)
{
    while (*s) uart_putc(*s++);
}

int main(void)
{
    /* 1a. 显式设置系统时钟: HSI=8MHz, AHB/APB2 不分频 */
    RCC_CFGR = 0x00000000;

    /* 1b. 使能外设时钟 */
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN | RCC_APB2ENR_IOPCEN;

    /* 小延迟让时钟稳定 */
    for (volatile int i = 0; i < 100; i++) __asm__("nop");

    /* 2a. PA9  = USART1_TX (AF push-pull, 2MHz) */
    GPIOA->CRH &= ~(0xFU << 4);
    GPIOA->CRH |=  (0xBU << 4);

    /* 2b. PA10 = USART1_RX (input floating) */
    GPIOA->CRH &= ~(0xFU << 8);
    GPIOA->CRH |=  (0x4U << 8);

    /* 3. USART1: 115200 @ 8MHz HSI → BRR = 8M/(16*115200) = 4.34 → 0x45 */
    USART1->BRR  = 0x45;
    USART1->CR1 |= USART_CR1_TE;         /* 发送使能 */
    USART1->CR1 |= USART_CR1_UE;         /* USART 使能 */

    /* 4. PC13 = LED (输出 push-pull, 50MHz) */
    GPIOC->CRH &= ~(0xFU << 20);
    GPIOC->CRH |=  (0x3U << 20);

    /* 5. 启动信号: LED 快闪 3 次确认固件运行 */
    for (int k = 0; k < 3; k++) {
        GPIOC->BRR  = (1U << 13);     /* LED ON */
        for (volatile int i = 0; i < 100000; i++);
        GPIOC->BSRR = (1U << 13);     /* LED OFF */
        for (volatile int i = 0; i < 100000; i++);
    }

    /* 6. 发送 Hello — 带超时保护 */
    uart_puts("\r\n===== Hello from Blue Pill =====\r\n");

    /* 7. 循环闪烁 LED + 输出字符 */
    int count = 0;
    while (1)
    {
        GPIOC->BRR  = (1U << 13);   /* LED ON (低电平) */
        for (volatile int i = 0; i < 200000; i++);

        GPIOC->BSRR = (1U << 13);   /* LED OFF (高电平) */
        for (volatile int i = 0; i < 200000; i++);

        uart_puts("Tick ");
        count++;
        if (count >= 10) { uart_puts("\r\n"); count = 0; }
    }
}