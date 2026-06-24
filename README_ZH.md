# flash_swl — Flash 简易磨损均衡存储库

[![测试套件](https://img.shields.io/badge/测试-11/11%20全部通过-brightgreen)](stm32_wokwi_test/)
[![代码量](https://img.shields.io/badge/代码-~460%20行-blue)](flash_swl_src/)
[![License](https://img.shields.io/badge/License-MIT-green)](LICENSE)

一款**极简、断电安全、带磨损均衡**的嵌入式 Flash 键值存储库。  
零依赖，~460 行 C 代码，每个存储实例占用 <200 字节 RAM，可在 Cortex-M3 上运行。

---

## 目录

- [为什么需要它？](#为什么需要它)
- [特性](#特性)
- [Flash 存储布局](#flash-存储布局)
- [工作原理](#工作原理)
  - [写入协议（断电安全）](#写入协议断电安全)
  - [读取恢复（掉电不丢数据）](#读取恢复掉电不丢数据)
  - [多扇区磨损均衡](#多扇区磨损均衡)
- [API](#api)
- [使用示例](#使用示例)
- [编译与测试](#编译与测试)
- [配置选项](#配置选项)
- [局限性与设计取舍](#局限性与设计取舍)
- [许可证](#许可证)

---

## 为什么需要它？

你有一个 MCU，内置几十 KB 的 Flash。你需要持久化存储配置参数、校准数据或固件状态。问题在于：

- Flash 只能整块擦除（通常是 4KB 一个扇区）
- 每个扇区有擦写寿命限制（通常 1~10 万次）
- 写入中途断电不能损坏已有数据

**flash_swl** 用一个单文件库解决了这三个问题，代码短到能一口气读完。

---

## 特性

| | |
|---|---|
| **断电安全写入** | 三阶段提交协议 — 任何时刻断电都不会丢失或损坏数据 |
| **磨损均衡** | 多扇区轮流使用，擦除次数均匀分布到所有扇区 |
| **重复数据跳过** | 新旧数据相同时不写入，延长 Flash 寿命 |
| **RAM 状态可丢失** | 所有元数据存储在 Flash 中，断电重启后完全恢复 |
| **硬件无关** | `flash_drive_t` 接口 — 只需 3 个回调函数适配任意 Flash |
| **编译时配置** | 一个 `#define` 切换单扇区 / 多扇区模式 |
| **极低资源占用** | 每个存储实例 <100 字节可变 RAM |

---

## Flash 存储布局

### 单扇区模式 (`MULTI_SECTOR_ROTA_EN = 0`)

```
扇区 (4096 字节)
┌──────────────────────────────────────────────────────────────────┐
│ 记录 0               │ 记录 1               │ 记录 2   ...       │
│ ┌──────────────────┐│┌──────────────────┐│                       │
│ │PRE│OK │LOSE│ 数据 │││PRE│OK │LOSE│ 数据 ││  ...0xFFFFFFFFFF...  │
│ │4B │4B │ 4B │ N B │││4B │4B │ 4B │ N B ││                      │
│ └──────────────────┘│└──────────────────┘│                       │
│    步长 = N+12      │    步长 = N+12      │                       │
└──────────────────────────────────────────────────────────────────┘
```

### 多扇区模式 (`MULTI_SECTOR_ROTA_EN = 1`)

```
扇区 0 (4096 字节)              扇区 1               扇区 2 ...
┌──────────────────────────┐  ┌──────────────────────┐  ┌─────────
│ Epoch 头 (16B)           │  │ Epoch 头             │  │
│ ┌──────────────────────┐ │  │ [PRE|OK|LOSE|epoch=2]│  │
│ │PRE│OK│LOSE│epoch=1   │ │  ├──────────────────────┤  │
│ └──────────────────────┘ │  │ 记录 0               │  │
├──────────────────────────┤  │ 记录 1               │  │
│ 记录 0 (N+12 B)          │  │ ...                   │  │
│ 记录 1 (N+12 B)          │  └──────────────────────┘  │
│ ...                      │                             │
└──────────────────────────┘                             └─────────
     活跃扇区 = epoch 值最大的扇区
```

### 标志位定义

| 标志 | 值 | 含义 |
|------|-------|---------|
| `PRE`  | `0x11111111` | 正在写入（数据可能不完整） |
| `OK`   | `0xA5A5A5A5` | 写入完成，记录有效 |
| `LOSE` | `0x00000000` | 上一条记录已作废 |
| `INVID` | `0xFFFFFFFF` | 已擦除 / 空闲空间 |

---

## 工作原理

### 写入协议（断电安全）

每次 `flash_swl_store` 通过**三阶段提交**写入一条新记录：

```
阶段 1: 写 PRE 标志        ──►  标记"正在写入"
阶段 2: 写用户数据         ──►  数据写入标志位之后
阶段 3: 写 OK 标志         ──►  标记"写入完成"
清理:   清除上一条的 LOSE   ──►  作废旧记录
```

**各阶段断电的后果：**

| 断电时机 | 下次读取时 |
|---------|-----------|
| 阶段 1 或 2 | PRE≠OK，`flash_swl_read` 跳过此记录，返回上一条有效记录 |
| 阶段 3 未生效 | 同上 |
| 阶段 3 完成 | 此记录成为新的活跃数据 |
| 清理未完成 | 新旧两条都有 OK 标志，地址更高的（后写的）胜出 |

**不存在"写入空洞"** — 已有数据从不原地覆盖，每次 `store` 都追加到新位置。

### 读取恢复（掉电不丢数据）

`flash_swl_read` 完全从 Flash 重建状态：

```
1. 从扇区起始位置开始扫描，步长 = (size + 12)
2. 每条记录：
   - PRE=0x11111111 且 OK=INVID  →  写入中断，跳过
   - OK=0xA5A5A5A5 且 LOSE≠0     →  有效记录，记住
   - OK≠0xA5 且 PRE≠0x1111       →  损坏/无效，跳过
   - 所有标志 = 0xFFFFFFFF        →  数据结束
3. 返回最后一条有效记录（地址最高 = 最新）
```

**核心思想：** 所有状态都在 Flash 里，RAM 只是个缓存。

### 多扇区磨损均衡

当 `MULTI_SECTOR_ROTA_EN = 1` 且扇区写满时：

```
1. 在环形 sector_table 中找到下一扇区
2. 擦除该扇区（包含最旧的数据）
3. 先将用户数据写入新扇区
4. 再写入 epoch 头（提交扇区切换）
```

**为什么"先写数据，再提交 epoch"？** 如果第 3 步和第 4 步之间断电，新扇区有有效数据但没有有效 epoch。旧扇区仍然有最高 epoch，`flash_swl_read` 会正确找到旧数据。新扇区的孤儿数据会在下次旋转时被擦除。

**上电恢复流程：**

```
1. 读取每个扇区的 epoch 头
2. epoch 值最大的有效扇区 = "活跃扇区"
3. 扫描该扇区找到最新的有效数据记录
4. (回退) 如果活跃扇区没有数据，扫描所有其他扇区
   — 处理"数据已写入但 epoch 提交失败"的边缘情况
```

---

## API

### 类型定义

```c
/* Flash 驱动 — 为你的硬件实现这 3 个回调 */
typedef struct {
    int (*flash_page_write)(uint32_t adr, uint16_t dlen, uint8_t *pdata);
    int (*flash_page_read)(uint32_t adr, uint16_t dlen, uint8_t *pdata);
    int (*flash_page_erase_sector)(uint32_t adr);
} flash_drive_t;

/* 存储实例 — 每个需要持久化的"变量"一个实例 */
typedef struct {
    uint32_t *p_adr;            /* 当前写入位置（库自动维护） */
    uint32_t  adr_base;         /* 活跃扇区基地址（库自动维护） */
#if MULTI_SECTOR_ROTA_EN
    const uint32_t *sector_table;  /* 扇区基地址数组 */
    uint32_t  sector_count;        /* 扇区数量（≥ 2） */
    uint32_t  epoch;               /* 缓存的 epoch（库自动维护） */
#endif
} swl_store_para_t;
```

### 函数

```c
/**
 * 将数据写入 Flash（带磨损均衡）。
 *
 * @param pdata      待写入数据的指针
 * @param store_para 存储实例（首次使用前必须置零）
 * @param size       数据字节数。同一 store_para 的所有调用必须用相同的 size
 *                   （库以此作为固定扫描步长）。
 * @param flash_obj  Flash 驱动。传 NULL 使用默认驱动。
 * @return 0 成功，-1 失败
 */
int flash_swl_store(uint8_t *pdata, swl_store_para_t *store_para,
                    uint32_t size, flash_drive_t *flash_obj);

/**
 * 从 Flash 读取最新存储的数据。
 *
 * @param pdata      输出缓冲区（调用者提供，至少 size 字节）
 * @param store_para 存储实例（断电后可以全新置零 — 库会从 Flash 恢复状态）
 * @param size       数据字节数。必须与 store() 使用的 size 一致。
 * @param flash_obj  Flash 驱动。传 NULL 使用默认驱动。
 * @return 0 成功，-1 未找到有效数据（如空 Flash）
 */
int flash_swl_read(uint8_t *pdata, swl_store_para_t *store_para,
                   uint32_t size, flash_drive_t *flash_obj);
```

### ⚠️ 重要约束

> **固定步长：** 同一 `swl_store_para_t` 的所有 `store` 和 `read` 调用必须使用相同的 `size`。库用 `(size + 12)` 作为扫描步长。混用不同 size 会导致读到错误数据。

> **扇区表常驻内存：** 多扇区模式下，`sector_table` 数组必须在持久化内存中（全局/静态变量，不能在栈上）。它定义了扇区的物理布局。

> **首次使用前置零：** 首次使用 `store_para` 前初始化为全零。断电重启后，重新置零 — 库会从 Flash 恢复状态。

---

## 使用示例

```c
#include "flash_swl.h"

/* === 多扇区模式（带磨损均衡）=== */

/* 扇区布局: 4 个扇区，每个 4KB，位于 MCU 内部 Flash */
static const uint32_t sector_table[] = {
    0x0800F000,  /* 扇区 0 */
    0x08010000,  /* 扇区 1 */
    0x08011000,  /* 扇区 2 */
    0x08012000,  /* 扇区 3 */
};

/* STM32F103 Flash 驱动（示例） */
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

    /* 初始化存储实例（全零 = 让库从 Flash 恢复） */
    uint32_t cur_adr = 0;
    swl_store_para_t cfg = {
        .p_adr        = &cur_adr,
        .sector_table = sector_table,
        .sector_count = 4,
        /* .adr_base = 0, .epoch = 0 — 库会自动探测 */
    };

    /* 存储数据 */
    uint8_t data[64];
    memset(data, 0xAB, sizeof(data));
    flash_swl_store(data, &cfg, sizeof(data), &drv);  /* 64 字节 */

    /* ... 断电重启 ... */

    /* 重启后恢复状态 */
    swl_store_para_t cfg_new = { .p_adr = &cur_adr,
                                  .sector_table = sector_table,
                                  .sector_count = 4 };
    uint8_t recovered[64];
    if (flash_swl_read(recovered, &cfg_new, sizeof(recovered), &drv) == 0) {
        /* recovered[] 里就是最后存储的数据 */
    }
}
```

---

## 编译与测试

### 快速测试（Wokwi 模拟器）

在 [Wokwi](https://wokwi.com) 中打开 [stm32_wokwi_test/](stm32_wokwi_test/)，在模拟的 STM32F103 Blue Pill 上运行完整测试套件。

```
11 个测试，205 项断言 — 全部通过 ✓
```

### 本地编译

```bash
# 环境要求: arm-none-eabi-gcc (ARM GNU Toolchain)
cd stm32_wokwi_test

# 编译最小测试
arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -nostartfiles \
  -T STM32F103C8.ld \
  -o minimal_test.elf \
  startup_stm32f103.s minimal_test.c syscalls.c

# 编译完整测试套件（多扇区模式）
arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -nostartfiles \
  -T STM32F103C8.ld \
  -o flash_swl_wokwi.elf \
  startup_stm32f103.s main.c ../flash_swl_src/flash_swl.c syscalls.c \
  -I../flash_swl_src
```

### PC 端示例（无需硬件）

```bash
# 单扇区示例
gcc -o basic_usage examples/basic_usage.c flash_swl_src/flash_swl.c -Iflash_swl_src
./basic_usage

# 多扇区示例
gcc -o multi_sector_usage examples/multi_sector_usage.c flash_swl_src/flash_swl.c \
    -Iflash_swl_src
./multi_sector_usage
```

---

## 配置选项

编辑 `flash_swl.h`：

| 宏定义 | 默认值 | 说明 |
|--------|--------|------|
| `FLASH_SECTOR_SIZE` | `4096` | 扇区大小（字节），需匹配 MCU 的 Flash 页大小 |
| `MULTI_SECTOR_ROTA_EN` | `1` | `1` = 多扇区磨损均衡模式；`0` = 简单单扇区追加模式 |
| `FLASH_CHECK_SIZE_MAX` | `64` | 重复检测时每次比较的块大小 |
| `SIZE_SAVE_FLAG` | `12` | 每条记录的元数据大小（3 × 4 字节标志）。**请勿修改。** |

---

## 局限性与设计取舍

| 取舍 | 说明 |
|------|------|
| **固定记录大小** | 同一 `swl_store_para_t` 的所有调用必须使用相同的 `size`。存储变长数据需填充到最大尺寸。 |
| **仅追加，无压缩** | 旧记录通过 LOSE 标志作废，但不会单独回收空间。只有扇区旋转时的整块擦除才能回收。 |
| **无 CRC / 数据完整性校验** | 魔法数字标志提供基本的有效性检测，但数据区无校验。安全关键场景请在应用层加 CRC。 |
| **单写者** | 不支持并发。flash_swl 为单线程裸机固件设计。 |
| **扇区数量** | 多扇区模式要求 ≥ 2 个扇区。实践中 4–8 个扇区最佳。 |
| **无坏块管理** | 假设所有扇区正常。损坏扇区需在驱动层处理。 |
| **阻塞式擦除** | 扇区擦除（通常 20–200ms）在 `store` 中同步执行。规划应用时序时请注意。 |

### 不适用 flash_swl 的场景

- 需要**文件系统**（目录+文件）→ 使用 LittleFS 或 SPIFFS
- 需要**变长记录**且频繁更新 → 考虑日志型文件系统
- 需要**亚毫秒级写入延迟** → flash_swl 的扇区擦除是阻塞的
- 需要**加密**或跨异构扇区磨损均衡 → 使用完整的 NVM 方案

### flash_swl 的理想场景

- 存储**设备配置**（几百字节）
- 持久化**校准常数**
- 保存**固件更新状态** / 启动计数器
- 任何让你觉得"要是有一小块 EEPROM 就好了"的场景

---

## 许可证

MIT License — 详见 [LICENSE](LICENSE) 文件。

---

## 致谢

flash_swl 最初由 [@hebing](https://github.com/434631138) 为需要可靠配置存储的嵌入式 IoT 设备开发。

测试套件和多扇区模式在 [Wokwi](https://wokwi.com) STM32F103 模拟器上完成验证。
