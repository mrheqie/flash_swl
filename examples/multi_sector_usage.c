/**
 * flash_swl — Multi-Sector Wear-Leveled Example
 *
 * Demonstrates: multi-sector rotation, epoch-based recovery, full wrap-around
 *
 * This example uses a MOCK flash driver (16KB RAM = 4 sectors × 4KB).
 * Replace with your real flash driver + sector table for hardware use.
 *
 * Build:
 *   gcc -o multi_sector_usage multi_sector_usage.c ../flash_swl_src/flash_swl.c \
 *       -I../flash_swl_src
 *   ./multi_sector_usage
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* ===================================================================
 * flash_swl config — multi-sector mode
 * =================================================================== */
#define FLASH_SECTOR_SIZE       4096
#define MULTI_SECTOR_ROTA_EN    1       /* enable wear leveling */
#include "../flash_swl_src/flash_swl.h"

/* ===================================================================
 * Mock Flash Driver (16KB RAM = 4 sectors × 4KB)
 * =================================================================== */
#define SECTOR_COUNT 4
static uint8_t mock_flash[FLASH_SECTOR_SIZE * SECTOR_COUNT] __attribute__((aligned(4)));

__attribute__((constructor)) static void mock_init(void) {
    memset(mock_flash, 0xFF, sizeof(mock_flash));
}

static int mock_write(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        if (adr + i >= sizeof(mock_flash)) return -1;
        if ((mock_flash[adr + i] & pdata[i]) != pdata[i]) return -1;
        mock_flash[adr + i] = pdata[i];
    }
    return 0;
}

static int mock_read(uint32_t adr, uint16_t dlen, uint8_t *pdata)
{
    for (uint16_t i = 0; i < dlen; i++) {
        if (adr + i >= sizeof(mock_flash)) return -1;
        pdata[i] = mock_flash[adr + i];
    }
    return 0;
}

static int mock_erase(uint32_t adr)
{
    uint32_t base = (adr / FLASH_SECTOR_SIZE) * FLASH_SECTOR_SIZE;
    if (base >= sizeof(mock_flash)) return -1;
    memset(&mock_flash[base], 0xFF, FLASH_SECTOR_SIZE);
    return 0;
}

/* ===================================================================
 * Sector table (MUST be const/static — library reads it after power loss)
 * =================================================================== */
static const uint32_t sector_table[SECTOR_COUNT] = {
    0 * FLASH_SECTOR_SIZE,
    1 * FLASH_SECTOR_SIZE,
    2 * FLASH_SECTOR_SIZE,
    3 * FLASH_SECTOR_SIZE,
};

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

    int pass = 0, fail = 0;
    #define CHECK(cond, msg) do { \
        printf("  [%s] %s\n", (cond) ? "PASS" : "FAIL", msg); \
        if (cond) pass++; else fail++; \
    } while(0)

    /* CRITICAL: flash_swl requires the SAME size for all store/read calls
     * on the same swl_store_para_t. The library uses (size+12) as a fixed
     * stride when scanning flash. Mixing sizes produces garbage results. */
    #define DATA_SIZE 128

    uint32_t cur = 0;
    swl_store_para_t sp = {
        .p_adr        = &cur,
        .sector_table = sector_table,
        .sector_count = SECTOR_COUNT,
    };
    uint8_t buf[DATA_SIZE];

    /* --- Test 1: Basic store/read --- */
    printf("=== Test 1: Basic Store/Read ===\n");

    memset(buf, 0, DATA_SIZE);
    memcpy(buf, "Multi-sector hello!", 20);
    int ret = flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    CHECK(ret == 0, "Store succeeds");
    CHECK(sp.epoch == 1, "Epoch initialized to 1");

    uint8_t out[DATA_SIZE];
    memset(out, 0, sizeof(out));
    ret = flash_swl_read(out, &sp, DATA_SIZE, &drv);
    CHECK(ret == 0, "Read succeeds");
    CHECK(memcmp(out, buf, DATA_SIZE) == 0, "Data matches");

    /* --- Test 2: Fill sector to trigger rotation --- */
    printf("\n=== Test 2: Trigger Sector Rotation ===\n");

    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE) /
                         (DATA_SIZE + SIZE_SAVE_FLAG);
    printf("  Max slots per sector: %u\n", (unsigned)max_slots);

    uint32_t start_epoch = sp.epoch;
    for (uint32_t i = 0; i < max_slots + 3; i++) {
        memset(buf, (int)(0xAA + i), DATA_SIZE);
        flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    }
    CHECK(sp.epoch > start_epoch, "Sector rotated (epoch advanced)");
    printf("  Epoch: %u → %u, Active sector base: %u\n",
           (unsigned)start_epoch, (unsigned)sp.epoch, (unsigned)sp.adr_base);

    /* --- Test 3: Power-loss recovery after rotation --- */
    printf("\n=== Test 3: Power-Loss Recovery ===\n");
    printf("  (Discarding RAM state...)\n");

    /* Store a known marker after rotation */
    memset(buf, 0, DATA_SIZE);
    memcpy(buf, "POST-ROTATION-MARKER", 20);
    flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    uint32_t epoch_before_pl = sp.epoch;

    /* Simulate power loss — lose all RAM state */
    uint32_t new_cur = 0;
    memset(&sp, 0, sizeof(sp));
    sp.p_adr        = &new_cur;
    sp.sector_table = sector_table;
    sp.sector_count = SECTOR_COUNT;

    /* Recover */
    memset(out, 0, sizeof(out));
    ret = flash_swl_read(out, &sp, DATA_SIZE, &drv);
    CHECK(ret == 0, "Data recovered after power loss");
    CHECK(memcmp(out, buf, DATA_SIZE) == 0, "Marker matches after PL");
    CHECK(sp.epoch == epoch_before_pl, "Epoch correctly recovered from flash");
    printf("  Recovered epoch: %u, Data: '%s'\n",
           (unsigned)sp.epoch, out);

    /* --- Test 4: Full wrap-around (fill all 4 sectors) --- */
    printf("\n=== Test 4: Full Wrap-Around ===\n");

    uint32_t slots_to_fill = max_slots * SECTOR_COUNT + 5;
    printf("  Writing %u slots to force wrap-around...\n", (unsigned)slots_to_fill);

    for (uint32_t i = 0; i < slots_to_fill; i++) {
        memset(buf, (int)(0xBB + i), DATA_SIZE);
        flash_swl_store(buf, &sp, DATA_SIZE, &drv);
    }

    CHECK(sp.epoch >= SECTOR_COUNT, "Wrapped through all sectors");
    printf("  Final epoch: %u, Active sector: %u\n",
           (unsigned)sp.epoch, (unsigned)(sp.adr_base / FLASH_SECTOR_SIZE));

    /* Verify last data survives power-loss recovery */
    memset(buf, (int)(0xBB + slots_to_fill - 1), DATA_SIZE);

    memset(&sp, 0, sizeof(sp));
    sp.p_adr = &new_cur;
    sp.sector_table = sector_table;
    sp.sector_count = SECTOR_COUNT;

    uint8_t final_out[DATA_SIZE];
    ret = flash_swl_read(final_out, &sp, DATA_SIZE, &drv);
    CHECK(ret == 0, "Read after full wrap + PL");
    CHECK(memcmp(final_out, buf, DATA_SIZE) == 0,
          "Data intact after full wrap-around");

    #undef DATA_SIZE

    /* --- Result --- */
    printf("\n========================================\n");
    printf("  Results: %d PASS, %d FAIL, %d TOTAL\n",
           pass, fail, pass + fail);
    printf("  %s\n", fail ? "*** SOME TESTS FAILED ***" : "ALL TESTS PASSED!");
    printf("========================================\n");
    return fail ? 1 : 0;
}
