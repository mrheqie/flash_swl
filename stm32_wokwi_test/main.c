/**
 * flash_swl — STM32F103 Wokwi Entry Point
 *
 * Platform layer: platform.c (USART, LED, mock flash)
 * Test logic:     ../tests/test_suite.c
 *
 * This file just prints the header and calls the test suite.
 */
#include "../tests/test_suite.h"

int main(void)
{
    test_platform_init();

    test_platform_println("");
    test_platform_println("================================================");
    test_platform_println("  flash_swl Multi-Sector Test Suite");
    test_platform_println("  MODE: MULTI_SECTOR_ROTA_EN = 1");
    test_platform_println("  Sectors: 4 x 4096B = 16KB Mock Flash");
    test_platform_println("  Platform: STM32F103 Wokwi (USART1)");
    test_platform_println("================================================");

    test_suite_run();

    while (1) { __asm__("wfi"); }
    return 0;
}