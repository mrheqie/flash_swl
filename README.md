# flash_swl — Flash Simple Wear Leveling

[![Test Suite](https://img.shields.io/badge/tests-11%2F11%20PASS-brightgreen)](stm32_wokwi_test/)
[![Lines of Code](https://img.shields.io/badge/code-~460%20lines-blue)](flash_swl_src/)
[![License](https://img.shields.io/badge/license-MIT-green)](LICENSE)

A **minimal, crash-safe, wear-leveled key-value storage** for embedded flash memory.  
Zero dependencies. ~460 lines of C. Fits on a Cortex-M3 with <200 bytes of RAM per store instance.

---

## Table of Contents

- [Why?](#why)
- [Features](#features)
- [On-Flash Format](#on-flash-format)
- [How It Works](#how-it-works)
  - [Write Protocol (Crash-Safe)](#write-protocol-crash-safe)
  - [Read Recovery (Power-Loss Safe)](#read-recovery-power-loss-safe)
  - [Multi-Sector Wear Leveling](#multi-sector-wear-leveling)
- [API](#api)
- [Usage Example](#usage-example)
- [Building & Testing](#building--testing)
- [Configuration](#configuration)
- [Limitations & Design Trade-offs](#limitations--design-trade-offs)
- [License](#license)

---

## Why?

You have an MCU with a few KB of internal flash. You need to persist configuration, calibration data, or firmware state. The catch:

- Flash can only be erased in large blocks (typically 4 KB sectors)
- Each sector has a limited erase-cycle lifetime (typically 10,000–100,000)
- If power fails mid-write, you must not corrupt existing data

**flash_swl** solves all three with a single-file library that is small enough to read in one sitting.

---

## Features

| | |
|---|---|
| **Crash-safe writes** | Three-phase commit protocol — no corruption window on power loss |
| **Wear leveling** | Multi-sector rotation distributes erases evenly across all sectors |
| **Duplicate suppression** | Identical data is not re-written (saves flash life) |
| **No RAM state dependency** | All metadata lives in flash; full recovery after power cycle |
| **Hardware agnostic** | `flash_drive_t` interface — adapts to any flash with 3 callbacks |
| **Compile-time config** | Single-sector or multi-sector (wear-leveled) mode via one `#define` |
| **Tiny footprint** | <100 bytes of mutable RAM per store instance |

---

## On-Flash Format

### Single-Sector Mode (`MULTI_SECTOR_ROTA_EN = 0`)

```
Sector (4096 bytes)
┌──────────────────────────────────────────────────────────────────┐
│ Slot 0              │ Slot 1              │ Slot 2    ...       │
│ ┌──────────────────┐│┌──────────────────┐│                       │
│ │PRE│OK │LOSE│ DATA │││PRE│OK │LOSE│ DATA ││  ...0xFFFFFFFFFF...  │
│ │4B │4B │ 4B │  N B │││4B │4B │ 4B │  N B ││                      │
│ └──────────────────┘│└──────────────────┘│                       │
│     stride = N+12   │     stride = N+12   │                       │
└──────────────────────────────────────────────────────────────────┘
```

### Multi-Sector Mode (`MULTI_SECTOR_ROTA_EN = 1`)

```
Sector 0 (4096 bytes)          Sector 1               Sector 2 ...
┌──────────────────────────┐  ┌──────────────────────┐  ┌─────────
│ Epoch Header (16B)       │  │ Epoch Header         │  │
│ ┌──────────────────────┐ │  │ [PRE|OK|LOSE|epoch=2]│  │
│ │PRE│OK│LOSE│epoch=1   │ │  ├──────────────────────┤  │
│ │4B │4B│ 4B │   4B     │ │  │ Slot 0               │  │
│ └──────────────────────┘ │  │ Slot 1               │  │
├──────────────────────────┤  │ ...                   │  │
│ Slot 0 (N+12 B)          │  └──────────────────────┘  │
│ Slot 1 (N+12 B)          │                             │
│ ...                      │                             │
└──────────────────────────┘                             └─────────
     Active sector = highest valid epoch
```

### Flag Values

| Flag | Value | Meaning |
|------|-------|---------|
| `PRE`  | `0x11111111` | Write in progress (data may be incomplete) |
| `OK`   | `0xA5A5A5A5` | Write complete, slot is valid |
| `LOSE` | `0x00000000` | Previous slot is superseded |
| `INVID` | `0xFFFFFFFF` | Erased / unused space |

---

## How It Works

### Write Protocol (Crash-Safe)

Every `flash_swl_store` writes a new slot using a **three-phase commit**:

```
Phase 1:  Write PRE flag        ──►  Marks slot as "writing"
Phase 2:  Write user data       ──►  Payload goes after flags
Phase 3:  Write OK flag         ──►  Marks slot as "done"
Cleanup:  Clear LOSE on prev    ──►  Supersedes the previous slot
```

**Power-loss behavior at each phase:**

| Power fails during... | On next read... |
|---|---|
| Phase 1 or 2 | PRE→OK, `flash_swl_read` skips this slot, returns previous valid slot |
| Phase 3 not yet visible | Same as above |
| Phase 3 complete | This slot is the new active data |
| Cleanup incomplete | Both old and new slots have OK; the later one (higher address) wins |

**No write hole exists.** Existing data is never overwritten in place — each `store` appends to a new location.

### Read Recovery (Power-Loss Safe)

`flash_swl_read` reconstructs state entirely from flash:

```
1. Scan sector from start, stepping by (size + 12)
2. At each slot:
   - PRE=0x11111111 AND OK=INVID  →  incomplete write, skip
   - OK=0xA5A5A5A5 AND LOSE≠0     →  valid record, remember it
   - OK!=0xA5 AND PRE!=0x1111     →  corrupted/invalid, skip
   - All flags = 0xFFFFFFFF       →  end of written data
3. Return the LAST valid record found (highest address = newest)
```

**Key insight:** All state is in flash. RAM is just a cache.

### Multi-Sector Wear Leveling

When `MULTI_SECTOR_ROTA_EN = 1` and a sector fills up:

```
1. Identify the next sector in the circular sector_table
2. Erase that sector (it contains the oldest data)
3. Write user data to the new sector FIRST
4. THEN write the epoch header (committing the sector switch)
```

**Why "data first, then epoch"?** If power fails between steps 3 and 4, the new sector has valid data but no valid epoch. The old sector still has the highest epoch, so `flash_swl_read` will correctly find the previous data. The orphaned data in the new sector gets erased on the next rotation.

**On power-up recovery:**

```
1. Read the epoch header of every sector
2. The sector with the highest valid epoch is the "active" one
3. Scan that sector for the latest valid data slot
4. (Fallback) If no data in active sector, scan all other sectors
   — handles the edge case where data was written but epoch commit failed
```

---

## API

### Types

```c
/* Flash driver — implement these 3 callbacks for your hardware */
typedef struct {
    int (*flash_page_write)(uint32_t adr, uint16_t dlen, uint8_t *pdata);
    int (*flash_page_read)(uint32_t adr, uint16_t dlen, uint8_t *pdata);
    int (*flash_page_erase_sector)(uint32_t adr);
} flash_drive_t;

/* Store instance — one per logical "variable" you want to persist */
typedef struct {
    uint32_t *p_adr;            /* current write position (set by lib) */
    uint32_t  adr_base;         /* base address of active sector (set by lib) */
#if MULTI_SECTOR_ROTA_EN
    const uint32_t *sector_table;  /* array of sector base addresses */
    uint32_t  sector_count;        /* number of sectors (≥ 2) */
    uint32_t  epoch;               /* cached epoch (set by lib) */
#endif
} swl_store_para_t;
```

### Functions

```c
/**
 * Store data to flash with wear leveling.
 *
 * @param pdata      Pointer to data to store
 * @param store_para Store instance (must be zero-initialized before first use)
 * @param size       Data size in bytes. MUST be the same for all calls
 *                   on this store_para (the library uses it as a fixed stride).
 * @param flash_obj  Flash driver. Pass NULL to use a previously-registered default.
 * @return 0 on success, -1 on error
 */
int flash_swl_store(uint8_t *pdata, swl_store_para_t *store_para,
                    uint32_t size, flash_drive_t *flash_obj);

/**
 * Read the latest stored data from flash.
 *
 * @param pdata      Output buffer (caller-provided, at least `size` bytes)
 * @param store_para Store instance (can be freshly zero-initialized after power loss)
 * @param size       Data size in bytes. MUST match the size used in store().
 * @param flash_obj  Flash driver. Pass NULL to use default.
 * @return 0 on success, -1 if no valid data found (e.g. empty flash)
 */
int flash_swl_read(uint8_t *pdata, swl_store_para_t *store_para,
                   uint32_t size, flash_drive_t *flash_obj);
```

### API Contracts (Important!)

> ⚠️ **Fixed stride:** All calls to `store` and `read` on the same `swl_store_para_t` MUST use the same `size`. The library uses `(size + 12)` as a fixed stride when scanning. Mixing sizes will return wrong data.

> ⚠️ **Persistent sector table:** In multi-sector mode, the `sector_table` array must reside in a persistent memory location (global/static, not stack). It defines the physical layout of sectors.

> ⚠️ **Zero-init:** Set `store_para` to all zeros before first use. After a power cycle, re-zero-init it — the library will recover state from flash.

---

## Usage Example

```c
#include "flash_swl.h"

/* === Multi-Sector Mode (Wear Leveled) === */

/* Sector layout: 4 sectors, 4 KB each, in internal flash */
static const uint32_t sector_table[] = {
    0x0800F000,  /* sector 0 */
    0x08010000,  /* sector 1 */
    0x08011000,  /* sector 2 */
    0x08012000,  /* sector 3 */
};

/* Flash driver for STM32F103 (example) */
static int my_flash_write(uint32_t adr, uint16_t len, uint8_t *data) {
    /* HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, adr, *(uint16_t*)data); ... */
    return 0;
}
static int my_flash_read(uint32_t adr, uint16_t len, uint8_t *data) {
    memcpy(data, (void*)adr, len);
    return 0;
}
static int my_flash_erase(uint32_t adr) {
    /* FLASH_EraseInitTypeDef cfg = {.TypeErase = FLASH_TYPEERASE_PAGES,
       .PageAddress = adr, .NbPages = 1}; ... */
    return 0;
}

int main(void) {
    flash_drive_t drv = {
        .flash_page_write        = my_flash_write,
        .flash_page_read         = my_flash_read,
        .flash_page_erase_sector = my_flash_erase,
    };

    /* Initialize store instance (zero = let library recover from flash) */
    uint32_t cur_adr = 0;
    swl_store_para_t cfg = {
        .p_adr        = &cur_adr,
        .sector_table = sector_table,
        .sector_count = 4,
        /* .adr_base = 0, .epoch = 0 — library will auto-detect */
    };

    /* Store some data */
    uint8_t data[64];
    memset(data, 0xAB, sizeof(data));
    flash_swl_store(data, &cfg, sizeof(data), &drv);  /* 64 bytes */

    /* ... power cycle ... */

    /* After reboot, recover state */
    swl_store_para_t cfg_new = { .p_adr = &cur_adr,
                                  .sector_table = sector_table,
                                  .sector_count = 4 };
    uint8_t recovered[64];
    if (flash_swl_read(recovered, &cfg_new, sizeof(recovered), &drv) == 0) {
        /* recovered[] now contains the last stored data */
    }
}
```

---

## Building & Testing

### Quick Test (Wokwi Simulator)

Open [stm32_wokwi_test/](stm32_wokwi_test/) in [Wokwi](https://wokwi.com) for a full test suite running on a simulated STM32F103 Blue Pill.

```
11 tests, 205 assertions — all passing ✓
```

### Build Locally

```bash
# Requirements: arm-none-eabi-gcc (ARM GNU Toolchain)
cd stm32_wokwi_test

# Compile the minimal hello-world test
arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -nostartfiles \
  -T STM32F103C8.ld \
  -o minimal_test.elf \
  startup_stm32f103.s minimal_test.c syscalls.c

# Compile the full test suite (multi-sector mode)
arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -nostartfiles \
  -T STM32F103C8.ld \
  -o flash_swl_wokwi.elf \
  startup_stm32f103.s main.c ../flash_swl_src/flash_swl.c syscalls.c \
  -I../flash_swl_src
```

---

## Configuration

Edit `flash_swl.h`:

| Define | Default | Description |
|--------|---------|-------------|
| `FLASH_SECTOR_SIZE` | `4096` | Sector size in bytes (match your MCU's flash page size) |
| `MULTI_SECTOR_ROTA_EN` | `1` | `1` = wear-leveled multi-sector mode; `0` = simple single-sector append |
| `FLASH_CHECK_SIZE_MAX` | `64` | Chunk size for duplicate-detection comparison |
| `SIZE_SAVE_FLAG` | `12` | Metadata per slot (3 × 4-byte flags). Do not change. |

---

## Limitations & Design Trade-offs

| Trade-off | Explanation |
|-----------|-------------|
| **Fixed slot size** | All calls through a given `swl_store_para_t` must use the same `size`. Storing variable-length data requires padding to the maximum expected size. |
| **Append-only, no compaction** | Old slots are invalidated (LOSE flag) but never reclaimed individually. Space is recovered only by sector erase during rotation. |
| **No CRC / data integrity** | Magic-number flags provide basic validity detection but no corruption detection on the data payload. For safety-critical use, CRC your data at the application layer. |
| **Single-writer** | No concurrency support. flash_swl is designed for single-threaded bare-metal firmware. |
| **Sector count** | Multi-sector mode requires ≥ 2 sectors. Practical sweet spot: 4–8 sectors. |
| **No bad-block management** | Assumes all sectors are healthy. Damaged sectors must be handled at the driver layer. |
| **Blocking erase** | Sector erases (typically 20–200ms) happen inline during `store`. Plan your application timing accordingly. |

### When NOT to use flash_swl

- You need a **filesystem** with directories and files → use LittleFS or SPIFFS
- You need **variable-length records** with frequent updates → consider a logging FS
- You need **sub-millisecond write latency** → flash_swl's sector erase is blocking
- You need **encryption or wear-leveling across heterogeneous sectors** → use a full NVM solution

### When flash_swl is ideal

- Storing **device configuration** (a few hundred bytes)
- Persisting **calibration constants**
- Saving **firmware update state** / boot counters
- Any scenario where you think "I wish I had a tiny EEPROM"

---

## License

MIT License — see [LICENSE](LICENSE) file.

---

## Acknowledgments

flash_swl was originally developed by [@hebing](https://github.com/434631138) for embedded IoT devices requiring reliable configuration storage on internal MCU flash.

Test suite and multi-sector mode validated on the [Wokwi](https://wokwi.com) STM32F103 simulator.
