/**
 * flash_swl — Platform-Independent Test Suite
 *
 * All 11 test cases live here. They only use the platform callbacks
 * declared in test_suite.h — no direct hardware access.
 *
 * The mock flash driver lives in the platform layer (see platform.c
 * or pc_platform.c). Each platform provides it via
 * test_platform_get_flash_driver().
 */
#include "test_suite.h"
#include <string.h>

/* ====================================================================
 * Test Framework
 * ==================================================================== */
static int test_pass = 0;
static int test_fail = 0;

static void test_header(const char *name)
{
    test_platform_puts("\r\n==== ");
    test_platform_puts(name);
    test_platform_puts(" ====\r\n");
}

static void check(int cond, const char *msg)
{
    if (cond) {
        test_platform_puts("  [PASS] ");
        test_pass++;
    } else {
        test_platform_puts("  [FAIL] ");
        test_fail++;
    }
    test_platform_puts(msg);
    test_platform_puts("\r\n");
}

/* ====================================================================
 * Shared State
 * ==================================================================== */
static const uint32_t sector_table[4] = {
    0 * FLASH_SECTOR_SIZE,
    1 * FLASH_SECTOR_SIZE,
    2 * FLASH_SECTOR_SIZE,
    3 * FLASH_SECTOR_SIZE,
};
#define SECTOR_COUNT 4

/* Erase all 4 sectors via the flash driver (replaces old mock_flash_all_erase) */
static void erase_all_sectors(flash_drive_t *drv)
{
    for (int i = 0; i < SECTOR_COUNT; i++) {
        drv->flash_page_erase_sector(sector_table[i]);
    }
}

static void init_multi_sp(swl_store_para_t *sp, uint32_t *cur_adr)
{
    memset(sp, 0, sizeof(*sp));
    sp->p_adr        = cur_adr;
    sp->adr_base     = 0;
    sp->sector_table = sector_table;
    sp->sector_count = SECTOR_COUNT;
    sp->epoch        = 0;
}

/* ====================================================================
 * Test 1: Empty flash read
 * ==================================================================== */
static void test_empty_read(flash_drive_t *drv)
{
    test_header("Empty flash read (multi-sector)");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);
    uint8_t buf[16];

    int ret = flash_swl_read(buf, &sp, sizeof(buf), drv);
    check(ret == -1, "Empty flash returns -1");
}

/* ====================================================================
 * Test 2: Basic Store -> Read
 * ==================================================================== */
static void test_store_read(flash_drive_t *drv)
{
    test_header("Basic Store -> Read (multi-sector)");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    const char *data_in = "Flash SWL on BluePill!";
    uint8_t data_out[32];

    int ret = flash_swl_store((uint8_t *)data_in, &sp, strlen(data_in) + 1, drv);
    check(ret == 0, "flash_swl_store success");
    check(sp.epoch == 1, "Epoch=1 after first store");

    memset(data_out, 0, sizeof(data_out));
    ret = flash_swl_read(data_out, &sp, strlen(data_in) + 1, drv);
    check(ret == 0, "flash_swl_read success");

    int match = (strcmp((char *)data_out, data_in) == 0);
    check(match, "Data matches");

    test_platform_puts("  Data: '");
    test_platform_puts((char *)data_out);
    test_platform_puts("'\r\n");
}

/* ====================================================================
 * Test 3: Multiple writes - last wins
 * ==================================================================== */
static void test_multiple_writes(flash_drive_t *drv)
{
    test_header("Multiple writes - last wins");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    char d1[] = "AAAA"; char d2[] = "BBBB"; char d3[] = "CCCC";
    uint8_t out[8] = {0};

    flash_swl_store((uint8_t *)d1, &sp, sizeof(d1), drv);
    flash_swl_store((uint8_t *)d2, &sp, sizeof(d2), drv);
    flash_swl_store((uint8_t *)d3, &sp, sizeof(d3), drv);

    flash_swl_read(out, &sp, sizeof(d3), drv);
    check(strcmp((char *)out, "CCCC") == 0, "Last write (CCCC) is active");
}

/* ====================================================================
 * Test 4: Duplicate data - skip write
 * ==================================================================== */
static void test_duplicate_skip(flash_drive_t *drv)
{
    test_header("Duplicate data - skip write");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    char data[] = "UniqueData12345";
    flash_swl_store((uint8_t *)data, &sp, sizeof(data), drv);
    uint32_t adr_after_first = cur_adr;

    flash_swl_store((uint8_t *)data, &sp, sizeof(data), drv);
    check(cur_adr == adr_after_first, "Addr unchanged (write skipped)");

    char data2[] = "DifferentData_67890";
    flash_swl_store((uint8_t *)data2, &sp, sizeof(data2), drv);
    check(cur_adr > adr_after_first, "Addr advanced (new write)");
}

/* ====================================================================
 * Test 5: Multi-sector rotation
 * ==================================================================== */
static void test_multi_sector_rotation(flash_drive_t *drv)
{
    test_header("Multi-sector rotation: sector0->sector1");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    uint8_t data[128];
    uint32_t slot_size = sizeof(data) + SIZE_SAVE_FLAG;
    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE) / slot_size;

    test_platform_puts("  Slot=");
    test_platform_print_dec(slot_size);
    test_platform_puts(", MaxSlots/sector=");
    test_platform_print_dec(max_slots);
    test_platform_puts("\r\n");

    uint32_t total = max_slots + 3;
    for (uint32_t i = 0; i < total; i++) {
        memset(data, (int)(0xAB + (i & 0x3F)), sizeof(data));
        int ret = flash_swl_store(data, &sp, sizeof(data), drv);
        check(ret == 0, "Store during rotation");
    }

    check(sp.epoch > 1, "Epoch advanced (sector rotated)");

    uint8_t out[128] = {0};
    memset(data, (int)(0xAB + ((total - 1) & 0x3F)), sizeof(data));
    int ret = flash_swl_read(out, &sp, sizeof(data), drv);
    check(ret == 0, "Read after rotation succeeds");
    check(memcmp(data, out, 128) == 0, "Last data correct after rotation");

    test_platform_puts("  Final epoch=");
    test_platform_print_dec(sp.epoch);
    test_platform_puts(", sector_base=");
    test_platform_print_dec(sp.adr_base);
    test_platform_puts("\r\n");
}

/* ====================================================================
 * Test 6: Power-loss recovery
 * ==================================================================== */
static void test_power_loss_recovery(flash_drive_t *drv)
{
    test_header("Power-loss recovery (multi-sector)");
    erase_all_sectors(drv);

    char data[] = "Persistent!";

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);
    flash_swl_store((uint8_t *)data, &sp, sizeof(data), drv);

    uint32_t saved_epoch = sp.epoch;
    uint32_t saved_base  = sp.adr_base;

    test_platform_puts("  Before PL: epoch=");
    test_platform_print_dec(saved_epoch);
    test_platform_puts(", base=");
    test_platform_print_dec(saved_base);
    test_platform_puts("\r\n");

    /* Simulate power loss */
    uint32_t new_cur = 0;
    init_multi_sp(&sp, &new_cur);

    uint8_t out[32] = {0};
    int ret = flash_swl_read(out, &sp, sizeof(data), drv);
    check(ret == 0, "Data recovered after power loss");
    check(strcmp((char *)out, data) == 0, "Recovered data matches");

    test_platform_puts("  After PL:  epoch=");
    test_platform_print_dec(sp.epoch);
    test_platform_puts(", base=");
    test_platform_print_dec(sp.adr_base);
    test_platform_puts("\r\n  Recovered: '");
    test_platform_puts((char *)out);
    test_platform_puts("'\r\n");
}

/* ====================================================================
 * Test 7: Power-loss after sector rotation
 * ==================================================================== */
static void test_power_loss_after_rotation(flash_drive_t *drv)
{
    test_header("Power-loss after sector rotation");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    uint8_t data[128];
    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE)
                         / (sizeof(data) + SIZE_SAVE_FLAG);

    char marker[] = "AFTER-ROTATION!";
    for (uint32_t i = 0; i < max_slots + 2; i++) {
        memset(data, (int)(0xCD + (i & 0x3F)), sizeof(data));
        flash_swl_store(data, &sp, sizeof(data), drv);
    }
    flash_swl_store((uint8_t *)marker, &sp, sizeof(marker), drv);

    uint32_t epoch_after = sp.epoch;
    check(epoch_after > 1, "Epoch > 1 (rotated at least once)");

    /* Power loss */
    uint32_t new_cur = 0;
    init_multi_sp(&sp, &new_cur);

    uint8_t out[32] = {0};
    int ret = flash_swl_read(out, &sp, sizeof(marker), drv);
    check(ret == 0, "Data recovered across sectors");
    check(strcmp((char *)out, marker) == 0, "Marker matches after rotation+PL");

    test_platform_puts("  Epoch after PL scan: ");
    test_platform_print_dec(sp.epoch);
    test_platform_puts("\r\n  Recovered: '");
    test_platform_puts((char *)out);
    test_platform_puts("'\r\n");
}

/* ====================================================================
 * Test 8: Full wrap-around
 * ==================================================================== */
static void test_full_wrap_around(flash_drive_t *drv)
{
    test_header("Full wrap-around: fill all 4 sectors");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    uint8_t data[128];
    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE)
                         / (sizeof(data) + SIZE_SAVE_FLAG);
    uint32_t total_to_fill = max_slots * SECTOR_COUNT + 3;

    test_platform_puts("  Filling ");
    test_platform_print_dec(total_to_fill);
    test_platform_puts(" slots across 4 sectors...\r\n");

    for (uint32_t i = 0; i < total_to_fill; i++) {
        memset(data, (int)(0xAA + (i & 0x3F)), sizeof(data));
        int ret = flash_swl_store(data, &sp, sizeof(data), drv);
        check(ret == 0, "Store during wrap-around");
    }

    check(sp.epoch >= 4, "Epoch >= 4 (wrapped around)");

    uint8_t out[128] = {0};
    memset(data, (int)(0xAA + ((total_to_fill - 1) & 0x3F)), sizeof(data));
    int ret = flash_swl_read(out, &sp, sizeof(data), drv);
    check(ret == 0, "Read after full wrap succeeds");
    check(memcmp(data, out, 128) == 0, "Data correct after full wrap");

    test_platform_puts("  Final epoch=");
    test_platform_print_dec(sp.epoch);
    test_platform_puts(", active_sector=");
    test_platform_print_dec(sp.adr_base / FLASH_SECTOR_SIZE);
    test_platform_puts("\r\n");
}

/* ====================================================================
 * Test 9: Multi-sector data isolation
 * ==================================================================== */
static void test_multi_sector_isolation(flash_drive_t *drv)
{
    test_header("Multi-sector data isolation");
    erase_all_sectors(drv);

    #define ISO_SLOT_SIZE 64
    uint8_t buf[ISO_SLOT_SIZE];

    uint32_t cur0 = 0;
    swl_store_para_t sp0;
    init_multi_sp(&sp0, &cur0);
    memset(buf, 0, ISO_SLOT_SIZE);
    memcpy(buf, "SECTOR-0-ORIGINAL", 17);
    flash_swl_store(buf, &sp0, ISO_SLOT_SIZE, drv);

    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE)
                         / (ISO_SLOT_SIZE + SIZE_SAVE_FLAG);
    for (uint32_t i = 0; i < max_slots + 5; i++) {
        memset(buf, (int)(0xBB + i), ISO_SLOT_SIZE);
        flash_swl_store(buf, &sp0, ISO_SLOT_SIZE, drv);
    }

    memset(buf, 0, ISO_SLOT_SIZE);
    memcpy(buf, "ACTIVE-SECTOR-DATA", 18);
    flash_swl_store(buf, &sp0, ISO_SLOT_SIZE, drv);

    uint8_t out[ISO_SLOT_SIZE];
    memset(out, 0, sizeof(out));
    int ret = flash_swl_read(out, &sp0, ISO_SLOT_SIZE, drv);
    check(ret == 0, "Read from active sector");
    check(memcmp(out, buf, ISO_SLOT_SIZE) == 0, "Active sector data correct");

    test_platform_puts("  Active sector base=");
    test_platform_print_dec(sp0.adr_base);
    test_platform_puts(", epoch=");
    test_platform_print_dec(sp0.epoch);
    test_platform_puts("\r\n  Current data: '");
    test_platform_puts((char *)out);
    test_platform_puts("'\r\n");
    #undef ISO_SLOT_SIZE
}

/* ====================================================================
 * Test 10: Single sector full -> auto rotate
 * ==================================================================== */
static void test_single_sector_full_rewrite(flash_drive_t *drv)
{
    test_header("Single sector full -> auto erase/rewrite");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    uint8_t data[128];
    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE)
                         / (sizeof(data) + SIZE_SAVE_FLAG);

    for (uint32_t i = 0; i <= max_slots; i++) {
        memset(data, (int)(0xAB + (i & 0x3F)), sizeof(data));
        int ret = flash_swl_store(data, &sp, sizeof(data), drv);
        check(ret == 0, "Store ok");
    }

    uint8_t final_data[128];
    memset(final_data, 0xCC, sizeof(final_data));
    flash_swl_store(final_data, &sp, sizeof(final_data), drv);

    uint8_t out[128] = {0};
    int ret = flash_swl_read(out, &sp, sizeof(final_data), drv);
    check(ret == 0, "Read after sector full + auto-rotate");
    check(memcmp(final_data, out, 128) == 0, "Data correct after auto-rotate");
}

/* ====================================================================
 * Test 11: Epoch sequence
 * ==================================================================== */
static void test_epoch_sequence(flash_drive_t *drv)
{
    test_header("Epoch sequence during rotations");
    erase_all_sectors(drv);

    uint32_t cur_adr = 0;
    swl_store_para_t sp;
    init_multi_sp(&sp, &cur_adr);

    uint8_t data[200];
    uint32_t max_slots = (FLASH_SECTOR_SIZE - FLASH_SWL_SECTOR_HEADER_SIZE)
                         / (sizeof(data) + SIZE_SAVE_FLAG);

    test_platform_puts("  Slot=");
    test_platform_print_dec(sizeof(data) + SIZE_SAVE_FLAG);
    test_platform_puts(", MaxSlots/sector=");
    test_platform_print_dec(max_slots);
    test_platform_puts("\r\n");

    uint32_t last_epoch = 0;
    for (uint32_t i = 0; i < max_slots * 3 + 5; i++) {
        memset(data, (int)(0x55 + (i & 0x3F)), sizeof(data));
        flash_swl_store(data, &sp, sizeof(data), drv);

        if (sp.epoch != last_epoch) {
            test_platform_puts("  Epoch ");
            test_platform_print_dec(last_epoch);
            test_platform_puts(" -> ");
            test_platform_print_dec(sp.epoch);
            test_platform_puts("\r\n");
            last_epoch = sp.epoch;
        }
    }

    check(sp.epoch >= 3, "At least 3 sector rotations occurred");
    test_platform_puts("  Final epoch=");
    test_platform_print_dec(sp.epoch);
    test_platform_puts("\r\n");
}

/* ====================================================================
 * Test Suite Runner
 * ==================================================================== */

int test_suite_run(void)
{
    test_pass = 0;
    test_fail = 0;

    flash_drive_t drv = test_platform_get_flash_driver();

    test_empty_read(&drv);
    test_store_read(&drv);
    test_multiple_writes(&drv);
    test_duplicate_skip(&drv);
    test_multi_sector_rotation(&drv);
    test_power_loss_recovery(&drv);
    test_power_loss_after_rotation(&drv);
    test_full_wrap_around(&drv);
    test_multi_sector_isolation(&drv);
    test_single_sector_full_rewrite(&drv);
    test_epoch_sequence(&drv);

    test_platform_puts("\r\n================================================\r\n");
    test_platform_puts("  Results: ");
    test_platform_print_dec(test_pass);
    test_platform_puts(" PASS, ");
    test_platform_print_dec(test_fail);
    test_platform_puts(" FAIL, ");
    test_platform_print_dec(test_pass + test_fail);
    test_platform_puts(" TOTAL\r\n");
    test_platform_println("================================================");

    if (test_fail > 0) {
        test_platform_println("  *** SOME TESTS FAILED ***");
        test_platform_failure();
    } else {
        test_platform_println("  All tests PASSED!");
        test_platform_success();
    }

    return test_fail;
}
