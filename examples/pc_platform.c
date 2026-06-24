/**
 * flash_swl — PC Platform Layer
 *
 * Provides the 6 test_platform_*() callbacks using:
 *   - printf() for output
 *   - RAM buffer for mock flash
 *
 * Build:
 *   gcc -o flash_swl_test pc_platform.c ../tests/test_suite.c \
 *       ../flash_swl_src/flash_swl.c -I../flash_swl_src -I../tests
 *   ./flash_swl_test
 */
#include <stdio.h>
#include <string.h>
#include "../tests/test_suite.h"

/* ====================================================================
 * Platform Output
 * ==================================================================== */

void test_platform_init(void)
{
    /* Nothing to initialize on PC */
}

void test_platform_puts(const char *s)
{
    printf("%s", s);
}

void test_platform_print_dec(uint32_t val)
{
    printf("%u", (unsigned)val);
}

void test_platform_println(const char *s)
{
    printf("%s\n", s);
}

void test_platform_success(void)
{
    /* PC — nothing visual */
}

void test_platform_failure(void)
{
    /* PC — nothing visual */
}

/* ====================================================================
 * Mock Flash Driver
 * ==================================================================== */

#define MOCK_SIZE (FLASH_SECTOR_SIZE * 4)  /* 4 sectors */
static uint8_t mock_flash[MOCK_SIZE];

__attribute__((constructor)) static void mock_init(void)
{
    memset(mock_flash, 0xFF, sizeof(mock_flash));
}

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

flash_drive_t test_platform_get_flash_driver(void)
{
    flash_drive_t drv = {
        .flash_page_write        = mock_write,
        .flash_page_read         = mock_read,
        .flash_page_erase_sector = mock_erase,
    };
    return drv;
}

/* ====================================================================
 * Main
 * ==================================================================== */
int main(void)
{
    test_platform_init();

    printf("\n================================================\n");
    printf("  flash_swl Test Suite (PC)\n");
    printf("  Platform: GCC + printf\n");
    printf("================================================\n");

    int failures = test_suite_run();

    return failures ? 1 : 0;
}
