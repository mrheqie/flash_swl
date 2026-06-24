/*
 * @Author: hebing 434631138@qq.com
 * @Date: 2023-11-27 16:06:39
 * @LastEditors: hebing 434631138@qq.com
 * @LastEditTime: 2023-12-22 17:22:45
 * @FilePath: \flash_swl\flash_swl.c
 * @Description: 
 * 
 * Copyright (c) 2023 by ${git_name_email}, All Rights Reserved. 
 */
#include "flash_swl.h"
#include <string.h>
//#include <SEGGER_RTT.h>
static uint16_t flash_write_err_cnt;
static flash_drive_t flash_obj_dft;

/**
 * @description: Scan the epoch slot at a sector base address.
 *               Validates the 3-flag header (OK set, LOSE not set) and reads the epoch value.
 * @param {uint32_t} sector_base - base address of the sector to scan
 * @param {uint32_t} *epoch_out - output: epoch value if the slot is valid
 * @param {flash_drive_t} *flash_obj - flash driver interface
 * @return {int} 1 if a valid epoch slot was found, 0 otherwise
 */
static int flash_swl_scan_epoch_slot(uint32_t sector_base, uint32_t *epoch_out, flash_drive_t *flash_obj)
{
    flash_obj = flash_obj ? flash_obj : &flash_obj_dft;
    uint32_t header[4];  /* [PRE, OK, LOSE, epoch] = 16 bytes */
    flash_obj->flash_page_read(sector_base, FLASH_SWL_SECTOR_HEADER_SIZE, (uint8_t *)header);
    if ((SAVE_FLAG_OK == header[SAVE_OK_OFFSET]) && (SAVE_FLAG_LOSE != header[SAVE_LOSE_OFFSET]))
    {
        *epoch_out = header[3];
        return 1;
    }
    return 0;
}

/**
 * @description: Scan all sectors to find the one with the highest valid epoch.
 *               This is the "active" sector that contains the newest data.
 * @param {swl_store_para_t} *store_para - wear-leveling state (sector table, count)
 * @param {flash_drive_t} *flash_obj - flash driver interface
 * @param {uint32_t} *active_base - output: base address of the active sector
 * @param {uint32_t} *highest_epoch - output: epoch value of the active sector
 * @return {int} 1 if an active sector was found, 0 if all sectors are empty (first boot)
 */
static int flash_swl_find_active_sector(swl_store_para_t *store_para, flash_drive_t *flash_obj,
                                         uint32_t *active_base, uint32_t *highest_epoch)
{
    *highest_epoch = 0;
    *active_base = store_para->sector_table[0];
    int found = 0;

    for (uint32_t i = 0; i < store_para->sector_count; i++)
    {
        uint32_t base = store_para->sector_table[i];
        uint32_t epoch;
        if (flash_swl_scan_epoch_slot(base, &epoch, flash_obj))
        {
            if (epoch > *highest_epoch)
            {
                *highest_epoch = epoch;
                *active_base = base;
                found = 1;
            }
        }
    }
    return found;
}

/**
 * @description: Find the first free slot in the active sector by scanning for
 *               the first erased (0xFFFFFFFF) PRE-flag position.
 *               Sets *store_para->p_adr to that position.
 * @param {swl_store_para_t} *store_para - wear-leveling state
 * @param {uint32_t} size - user data size per slot
 * @param {uint32_t} start_offset - offset within sector where data slots begin
 * @param {flash_drive_t} *flash_obj - flash driver interface
 */
static void flash_swl_find_write_position(swl_store_para_t *store_para, uint32_t size,
                                           uint32_t start_offset, flash_drive_t *flash_obj)
{
    flash_obj = flash_obj ? flash_obj : &flash_obj_dft;
    uint32_t size_save = size + SIZE_SAVE_FLAG;
    uint32_t limit = store_para->adr_base + FLASH_SECTOR_SIZE;
    uint32_t pos;

    for (pos = store_para->adr_base + start_offset; pos + size_save <= limit; pos += size_save)
    {
        uint32_t pre_flag;
        flash_obj->flash_page_read(pos, SIZE_FLAG, (uint8_t *)&pre_flag);
        if (SAVE_FLAG_INVID == pre_flag)
        {
            break;  /* found first free slot */
        }
    }
    *store_para->p_adr = pos;
}

/**
 * @description:
 * @param {uint32_t} adr
 * @param {uint8_t} *pdata
 * @param {uint32_t} size
 * @param {flash_drive_t} *flash_obj
 * @return {*}
 */
int flash_swl_data_cmp(uint32_t adr, const uint8_t *pdata, uint32_t size,flash_drive_t *flash_obj)
{
    flash_obj = flash_obj?flash_obj:&flash_obj_dft;
	uint8_t data_read[FLASH_CHECK_SIZE_MAX];
	int same = 1;
	uint32_t len = size;
	uint32_t pos = 0;
	while(len){
		uint32_t len_read = len > FLASH_CHECK_SIZE_MAX ? FLASH_CHECK_SIZE_MAX : len;
		uint32_t adr_read = adr + pos;
		const uint8_t *p_in = pdata + pos;
		flash_obj->flash_page_read(adr_read, len_read, data_read);
		if(memcmp(data_read, p_in, len_read)){
			same = 0;
            for(int i=0;i<len_read;i++){
				data_read[i] &= p_in[i];
				if(data_read[i] != p_in[i]){
					return FLASH_CMP_DIFF_AFTER_AND;
				}
			}
		}else{
			if((len <= FLASH_CHECK_SIZE_MAX) && same){
				return FLASH_CMP_ALL_SAME;
			}
		}
		len -= len_read;
		pos += len_read;
	}
	return FLASH_CMP_SAME_AFTER_AND;
}
/**
 * @description: 
 * @param {uint32_t} adr
 * @param {uint8_t} *in
 * @param {uint32_t} size
 * @param {flash_drive_t} *flash_obj
 * @return {*}
 */
int flash_swl_write_check(uint32_t adr,  uint8_t *in, uint32_t size,flash_drive_t *flash_obj)
{
	uint8_t data_read[FLASH_CHECK_SIZE_MAX];
	uint32_t len = size;
	uint32_t pos = 0;
	flash_obj = flash_obj?flash_obj:&flash_obj_dft;
    flash_obj->flash_page_write(adr,size,in);
	while(len){
		// just only 2 bytes different generally.because it just happen when add / del subscription adr.
		uint32_t len_read = len > FLASH_CHECK_SIZE_MAX ? FLASH_CHECK_SIZE_MAX : len;
		uint32_t adr_read = adr + pos;
        //uint8_t t_buf[FLASH_CHECK_SIZE_MAX]={0};
		const uint8_t *p_in = in+pos;
        //memcpy(t_buf,p_in,len_read);
		flash_obj->flash_page_read(adr_read, len_read, data_read);
		if(memcmp(data_read, p_in, len_read)){
			flash_write_err_cnt++;
			return -1;
		}
		len -= len_read;
		pos += len_read;
	}
	return 0;
}

/**
 * @description: 
 * @param {uint32_t} adr
 * @param {uint32_t} size
 * @param {uint8_t} *in
 * @param {flash_drive_t} *flash_obj
 * @return {*}
 */
int flash_swl_write_with_check(uint32_t adr, uint32_t size,  uint8_t *in,flash_drive_t *flash_obj)
{
	flash_obj = flash_obj?flash_obj:&flash_obj_dft;
    int err = 0;
	uint32_t save_flag = SAVE_FLAG_PRE;
    err += flash_swl_write_check(adr,(uint8_t *)&save_flag,SIZE_FLAG,flash_obj);
    err += flash_swl_write_check(adr+SIZE_SAVE_FLAG, in, size,flash_obj);
    save_flag = SAVE_FLAG_OK;
    err += flash_swl_write_check(adr+SIZE_FLAG,(uint8_t *)&save_flag,SIZE_FLAG,flash_obj);
	//flash_obj->flash_page_write(adr, size, (uint8_t *)in); // par "in" is in RAM, followed by const just indicating should not be changed.
	return err;
}
/**
 * @description: 
 * @param {uint8_t} *pdata
 * @param {swl_store_para_t} *store_para
 * @param {uint32_t} size
 * @param {flash_drive_t} *flash_obj
 * @return {*}
 */
int flash_swl_read(uint8_t *pdata,swl_store_para_t *store_para,uint32_t size,flash_drive_t *flash_obj)
{
    int err = -1;
    flash_obj = flash_obj?flash_obj:&flash_obj_dft;

    if (store_para->sector_count > 0)
    {
        /* === Multi-sector mode === */
        uint32_t active_base;
        uint32_t highest_epoch;
        uint32_t start_offset = 0;

        /* Step 1: Find the active sector (highest valid epoch across all sectors) */
        if (flash_swl_find_active_sector(store_para, flash_obj, &active_base, &highest_epoch))
        {
            start_offset = FLASH_SWL_SECTOR_HEADER_SIZE;  /* data starts after epoch header */
        }
        else
        {
            /* First boot: no epoch exists anywhere. Start from sector 0 offset 0. */
            active_base = store_para->sector_table[0];
            highest_epoch = 1;   /* base epoch for subsequent writes */
            start_offset = 0;
        }

        /* Update store_para with the discovered active sector */
        store_para->adr_base = active_base;
        store_para->epoch = highest_epoch;

        /* Step 2: Scan data slots in the active sector to find the latest valid record */
        {
            uint32_t i;
            for (i = start_offset; i < FLASH_SECTOR_SIZE; i += (size + SIZE_SAVE_FLAG))
            {
                *store_para->p_adr = active_base + i;
                uint32_t save_flag[SIZE_SAVE_FLAG / 4];
                flash_obj->flash_page_read(*store_para->p_adr, SIZE_SAVE_FLAG, (uint8_t *)&save_flag);
                if ((SAVE_FLAG_OK == save_flag[SAVE_OK_OFFSET]) && (SAVE_FLAG_LOSE != save_flag[SAVE_LOSE_OFFSET]))
                {
                    flash_obj->flash_page_read(*store_para->p_adr + SIZE_SAVE_FLAG, size, pdata);
                    err = 0;
                }
                else if ((SAVE_FLAG_PRE == save_flag[SAVE_PRE_OFFSET]) && (SAVE_FLAG_INVID == save_flag[SAVE_OK_OFFSET]))
                {
                    continue;
                }
                else if (save_flag[SAVE_PRE_OFFSET] != SAVE_FLAG_INVID)
                {
                    continue;   /* invalid / corrupted slot */
                }
                else
                {
                    break;      /* 0xFFFFFFFF: end of written data */
                }
            }
        }

        /* Step 3: Fallback — if active sector has no data, scan all other sectors. */
        if (err != 0)
        {
            uint32_t s;
            for (s = 0; s < store_para->sector_count; s++)
            {
                uint32_t sbase = store_para->sector_table[s];
                if (sbase == active_base) continue;

                uint32_t soff = 0;
                uint32_t epoch_chk = 0;
                if (flash_swl_scan_epoch_slot(sbase, &epoch_chk, flash_obj))
                {
                    soff = FLASH_SWL_SECTOR_HEADER_SIZE;
                }

                uint32_t j;
                for (j = soff; j < FLASH_SECTOR_SIZE; j += (size + SIZE_SAVE_FLAG))
                {
                    *store_para->p_adr = sbase + j;
                    uint32_t save_flag[SIZE_SAVE_FLAG / 4];
                    flash_obj->flash_page_read(*store_para->p_adr, SIZE_SAVE_FLAG, (uint8_t *)&save_flag);
                    if ((SAVE_FLAG_OK == save_flag[SAVE_OK_OFFSET]) && (SAVE_FLAG_LOSE != save_flag[SAVE_LOSE_OFFSET]))
                    {
                        flash_obj->flash_page_read(*store_para->p_adr + SIZE_SAVE_FLAG, size, pdata);
                        err = 0;
                        store_para->adr_base = sbase;
                        store_para->epoch = epoch_chk;
                    }
                    else if ((SAVE_FLAG_PRE == save_flag[SAVE_PRE_OFFSET]) && (SAVE_FLAG_INVID == save_flag[SAVE_OK_OFFSET]))
                    {
                        continue;
                    }
                    else if (save_flag[SAVE_PRE_OFFSET] != SAVE_FLAG_INVID)
                    {
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                if (err == 0) break;
            }
        }
    }
    else
    {
        /* === Single-sector mode === */
        for (int i = 0; i < (FLASH_SECTOR_SIZE); i += (size + SIZE_SAVE_FLAG))
        {
            *store_para->p_adr = store_para->adr_base + i;
            uint32_t save_flag[SIZE_SAVE_FLAG/4];
            flash_obj->flash_page_read(*store_para->p_adr, SIZE_SAVE_FLAG, (uint8_t*)&save_flag);
            if ((SAVE_FLAG_OK == save_flag[SAVE_OK_OFFSET]) && (SAVE_FLAG_LOSE != save_flag[SAVE_LOSE_OFFSET]))
            {
                flash_obj->flash_page_read(*store_para->p_adr + SIZE_SAVE_FLAG, size, pdata);
                err = 0;
            }
            else if ((SAVE_FLAG_PRE == save_flag[SAVE_PRE_OFFSET]) && (SAVE_FLAG_INVID == save_flag[SAVE_OK_OFFSET]))
            {
                continue;
            }
            else if (save_flag[SAVE_PRE_OFFSET] != SAVE_FLAG_INVID)
            {
                continue;   // invalid
            }
            else
            {
                break;      // 0xFF: end
            }
        }
    }

    return err;
}

/**
 * @description: 
 * @param {uint8_t} *pdata
 * @param {swl_store_para_t} *store_para
 * @param {uint32_t} size
 * @param {flash_drive_t} *flash_obj
 * @return {*}
 */
int flash_swl_store(uint8_t *pdata,swl_store_para_t *store_para,uint32_t size,flash_drive_t *flash_obj)
{
    int err = -1;
    uint32_t size_save = (size + SIZE_SAVE_FLAG);
    flash_obj = flash_obj?flash_obj:&flash_obj_dft;

    if (store_para->sector_count > 0)
    {
        /* --- Multi-sector: Reconciliation --- */
        uint32_t active_base, highest_epoch;
        if (flash_swl_find_active_sector(store_para, flash_obj, &active_base, &highest_epoch))
        {
            if (active_base != store_para->adr_base || store_para->epoch != highest_epoch)
            {
                store_para->adr_base = active_base;
                store_para->epoch = highest_epoch;
                flash_swl_find_write_position(store_para, size, FLASH_SWL_SECTOR_HEADER_SIZE, flash_obj);
            }
        }
        else
        {
            /* First boot: no sector has a valid epoch. Initialize sector 0. */
            store_para->adr_base = store_para->sector_table[0];
            store_para->epoch = 1;
            flash_obj->flash_page_erase_sector(store_para->adr_base);
            flash_swl_write_with_check(store_para->adr_base, sizeof(uint32_t), (uint8_t *)&store_para->epoch, flash_obj);
            *store_para->p_adr = store_para->adr_base + FLASH_SWL_SECTOR_HEADER_SIZE;
        }
    }

    /* --- Sector full check --- */
    if (*store_para->p_adr > (store_para->adr_base + FLASH_SECTOR_SIZE - size_save - SIZE_SAVE_FLAG))
    {
        if (store_para->sector_count > 1)
        {
            /* --- Multi-sector rotation --- */
            uint32_t curr_idx = 0;
            uint32_t i;
            for (i = 0; i < store_para->sector_count; i++)
            {
                if (store_para->sector_table[i] == store_para->adr_base)
                {
                    curr_idx = i;
                    break;
                }
            }
            uint32_t next_idx = (curr_idx + 1) % store_para->sector_count;
            uint32_t next_base = store_para->sector_table[next_idx];
            uint32_t new_epoch = store_para->epoch + 1;

            flash_obj->flash_page_erase_sector(next_base);

            uint32_t first_data_adr = next_base + FLASH_SWL_SECTOR_HEADER_SIZE;
            int werr = flash_swl_write_with_check(first_data_adr, size, pdata, flash_obj);
            if (werr != 0) return werr;

            werr = flash_swl_write_with_check(next_base, sizeof(uint32_t), (uint8_t *)&new_epoch, flash_obj);
            if (werr != 0) return werr;

            store_para->adr_base = next_base;
            store_para->epoch = new_epoch;
            *store_para->p_adr = first_data_adr + size_save;
            return 0;
        }
        else
        {
            /* Single-sector: rewind and erase */
            *store_para->p_adr = store_para->adr_base;
            flash_obj->flash_page_erase_sector(store_para->adr_base);
        }
    }

    /* --- Duplicate check (hardened with flag validation) --- */
    uint32_t adr_last = store_para->adr_base;
    if (*store_para->p_adr >= store_para->adr_base + size_save)
    {
        adr_last = *store_para->p_adr - size_save;
        uint32_t prev_flags[SIZE_SAVE_FLAG / 4];
        flash_obj->flash_page_read(adr_last, SIZE_SAVE_FLAG, (uint8_t *)prev_flags);
        if ((SAVE_FLAG_OK == prev_flags[SAVE_OK_OFFSET]) &&
            (SAVE_FLAG_LOSE != prev_flags[SAVE_LOSE_OFFSET]))
        {
            uint32_t adr_par_last = adr_last + SIZE_SAVE_FLAG;
            int ret = flash_swl_data_cmp(adr_par_last, pdata, size, flash_obj);
            if (FLASH_CMP_ALL_SAME == ret) return 0;
        }
    }

    /* --- Normal write path --- */
    err = flash_swl_write_with_check(*store_para->p_adr, size, pdata, flash_obj);
    if (0 == err)
    {
        if (*store_para->p_adr >= store_para->adr_base + size_save)
        {
            uint32_t zero = SAVE_FLAG_LOSE;
            flash_obj->flash_page_write(adr_last + (2 * SIZE_FLAG), SIZE_FLAG, (uint8_t *)&zero);
        }
        *store_para->p_adr += size_save;
    }

    return err;
}



