#ifndef _FLASH_SWL_H_
#define _FLASH_SWL_H_
#include <stdint.h>

/* ========================================================================
 * 用户可覆盖的配置宏（在 #include "flash_swl.h" 之前定义即可）
 * ======================================================================== */

/* 扇区大小（字节），需匹配 MCU 的 Flash 页大小 */
#ifndef FLASH_SECTOR_SIZE
#define FLASH_SECTOR_SIZE       (4096)
#endif

/* 重复检测时每次比较的块大小 */
#ifndef FLASH_CHECK_SIZE_MAX
#define FLASH_CHECK_SIZE_MAX	(64)
#endif

/* 每条记录的元数据大小: 3×4字节标志 (PRE, OK, LOSE) */
#ifndef SIZE_SAVE_FLAG
#define SIZE_SAVE_FLAG		    (12)
#endif

/* 单个标志位大小 */
#ifndef SIZE_FLAG
#define SIZE_FLAG		        (4)
#endif

/* 多扇区磨损均衡: 1=启用, 0=简单单扇区追加模式 */
#ifndef MULTI_SECTOR_ROTA_EN
#define MULTI_SECTOR_ROTA_EN  1
#endif

/* ========================================================================
 * 以下为内部宏，请勿修改
 * ======================================================================== */

#define SAVE_FLAG_PRE	(0x11111111)
#define SAVE_FLAG_OK    (0xA5A5A5A5)
#define SAVE_FLAG_LOSE  (0x00000000)
#define SAVE_FLAG_INVID (0xFFFFFFFF)

#define SAVE_PRE_OFFSET     0
#define SAVE_OK_OFFSET      1
#define SAVE_LOSE_OFFSET    2

#define FLASH_SWL_SECTOR_HEADER_SIZE  (SIZE_SAVE_FLAG + sizeof(uint32_t))  /* 16 bytes: 12B flags + 4B epoch */

enum{
	FLASH_CMP_DIFF_AFTER_AND	 = 0,
	FLASH_CMP_ALL_SAME,
	FLASH_CMP_SAME_AFTER_AND,
};

/* NOTE: struct layout is always the same regardless of MULTI_SECTOR_ROTA_EN.
 * This ensures ABI compatibility between compilation units. In single-sector
 * mode, leave sector_table/sector_count/epoch at zero. */
typedef struct{
    uint32_t *p_adr;
    uint32_t adr_base;
    const uint32_t *sector_table;  /* array of sector base addresses (must be static/const) */
    uint32_t sector_count;         /* number of sectors (>=2 = wear-leveling, 0 = single-sector) */
    uint32_t epoch;                /* cached epoch of the active sector (managed by lib) */
}swl_store_para_t;

typedef struct{
    int (*flash_page_write)(uint32_t adr,uint16_t dlen,uint8_t *pdata);
    int (*flash_page_read)(uint32_t adr,uint16_t dlen,uint8_t *pdata);
    int (*flash_page_erase_sector)(uint32_t adr);
}flash_drive_t;


int flash_swl_read(uint8_t *pdata,swl_store_para_t *store_para,uint32_t size,flash_drive_t *flash_obj);
int flash_swl_store(uint8_t *pdata,swl_store_para_t *store_para,uint32_t size,flash_drive_t *flash_obj);


#endif //_FLASH_SWL_H_