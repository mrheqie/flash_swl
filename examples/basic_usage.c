/**
 * flash_swl — Single-Sector Minimal Example
 *
 * Demonstrates: store → read → power-loss recovery
 *
 * This example uses a MOCK flash driver (RAM buffer simulating flash).
 * Replace with your real flash driver for hardware use.
 *
 * Build (standalone, no MCU needed):
 *   gcc -o basic_usage basic_usage.c ../flash_swl_src/flash_swl.c -I../flash_swl_src
 *   ./basic_usage
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* ===================================================================
 * flash_swl config (single-sector mode for simplicity)
 * =================================================================== */
#define FLASH_SECTOR_SIZE       4096
#define MULTI_SECTOR_ROTA_EN    0       /* single-sector mode */
#include "../flash_swl_src/flash_swl.h"

/* ===================================================================
 * Mock Flash Driver (RAM buffer simulating one 4KB flash sector)
 * =================================================================== */
static uint8_t mock_flash[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));

/* Flash cells start in erased state (all 0xFF) */
__attribute__((constructor)) static void mock_init(void) {
    memset(mock_flash, 0xFF, sizeof(mock_flash));
}

static int mock_write(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        if (adr + i >= FLASH_SECTOR_SIZE) return -1;
        if ((mock_flash[adr + i] & pdata[i]) != pdata[i]) return -1;
        mock_flash[adr + i] = pdata[i];
    }
    return 0;
}

static int mock_read(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        if (adr + i >= FLASH_SECTOR_SIZE) return -1;
        pdata[i] = mock_flash[adr + i];
    }
    return 0;
}

static int mock_erase(uint32_t adr)
{
    (void)adr;
    memset(mock_flash, 0xFF, FLASH_SECTOR_SIZE);
    return 0;
}

/* ===================================================================
 * Main
 * =================================================================== */
int main(void)
{
    flash_drive_t drv = {
        .flash_page_write        = mock_write,
        .flash_page_read         = mock_read,
        .flash_page_erase_sector = mock_erase,
    };

    /* CRITICAL: flash_swl requires the SAME size for all store/read calls
     * on the same swl_store_para_t. We use a fixed DATA_SIZE throughout. */
    #define DATA_SIZE 64

    uint32_t cur_adr = 0;
    swl_store_para_t sp = { .p_adr = &cur_adr, .adr_base = 0 };

    uint8_t buf[DATA_SIZE];
    uint8_t out[DATA_SIZE];

    /* --- Step 1: First-time store --- */
    printf("=== Step 1: Store ===\n");

    memset(buf, 0, DATA_SIZE);
    memcpy(buf, "Hello from flash_swl!", 21);
    int ret = flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    printf("  Store '%s': %s\n", buf, ret == 0 ? "OK" : "FAIL");

    /* --- Step 2: Read back --- */
    printf("\n=== Step 2: Read ===\n");

    memset(out, 0, sizeof(out));
    ret = flash_swl_read(out, &sp, DATA_SIZE, &drv);
    printf("  Read: '%s' (%s)\n", out, ret == 0 ? "OK" : "FAIL");

    /* --- Step 3: Update with new value --- */
    printf("\n=== Step 3: Update (overwrite) ===\n");

    memset(buf, 0, DATA_SIZE);
    memcpy(buf, "Updated value! 12345", 21);
    ret = flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    printf("  Store '%s': %s\n", buf, ret == 0 ? "OK" : "FAIL");

    memset(out, 0, sizeof(out));
    ret = flash_swl_read(out, &sp, DATA_SIZE, &drv);
    printf("  Read: '%s' (%s)\n", out, ret == 0 ? "OK" : "FAIL");

    /* --- Step 4: Simulate power loss --- */
    printf("\n=== Step 4: Simulate power loss ===\n");
    printf("  (RAM state discarded, recovering from flash...)\n");

    uint32_t new_cur = 0;
    memset(&sp, 0, sizeof(sp));
    sp.p_adr = &new_cur;

    memset(out, 0, sizeof(out));
    ret = flash_swl_read(out, &sp, DATA_SIZE, &drv);
    printf("  Recovered: '%s' (%s)\n", out, ret == 0 ? "OK" : "FAIL");

    /* --- Result --- */
    int pass = (ret == 0 && memcmp(out, buf, DATA_SIZE) == 0);
    printf("\n=== %s ===\n", pass ? "ALL PASSED" : "FAILED");

    #undef DATA_SIZE
    return pass ? 0 : 1;
}
