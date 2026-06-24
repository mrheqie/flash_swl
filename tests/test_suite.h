/**
 * flash_swl — Unified Test Suite Header
 *
 * This file declares the test suite entry point and the 6 platform
 * callbacks that every target must implement.
 *
 * Usage:
 *   1. Include this header in your platform main.c
 *   2. Implement the 6 `test_platform_*()` functions
 *   3. Call `test_suite_run()` — it returns the failure count
 *
 * Supported platforms:
 *   - PC (gcc, printf)         → examples/pc_platform.c
 *   - STM32 Wokwi (USART)      → stm32_wokwi_test/platform.c
 *   - Any MCU with a UART      → provide your own platform.c
 */
#ifndef TEST_SUITE_H
#define TEST_SUITE_H

#include <stdint.h>
#include "../flash_swl_src/flash_swl.h"

/* ====================================================================
 * Platform Callbacks — YOU implement these 6 functions
 * ==================================================================== */

/** One-time hardware init (clocks, GPIO, UART, etc.). Called first. */
extern void test_platform_init(void);

/** Output a null-terminated string (no newline added). */
extern void test_platform_puts(const char *s);

/** Output an unsigned 32-bit integer as decimal. */
extern void test_platform_print_dec(uint32_t val);

/** Output a string followed by a platform-appropriate newline. */
extern void test_platform_println(const char *s);

/** Return a fully-initialized flash_drive_t (mock or real). */
extern flash_drive_t test_platform_get_flash_driver(void);

/** Called when ALL tests pass (e.g. LED solid on). */
extern void test_platform_success(void);

/** Called when SOME tests fail (e.g. LED fast blink). */
extern void test_platform_failure(void);

/* ====================================================================
 * Test Suite Entry Point
 * ==================================================================== */

/**
 * Run all flash_swl tests.
 * @return 0 if all pass, otherwise the number of failures.
 */
int test_suite_run(void);

#endif /* TEST_SUITE_H */
