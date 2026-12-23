/**
 * @file    bl_flash_map.c
 * @brief   STM32F407VGT6 Flash 分区表 / 扇区(页)表与擦除计划
 * @version v1.3
 * @note    F407 擦除单元为扇区(sector)，无「页」概念；本文件即方案中的「页表」实体。
 *          扇区布局：S0~S3 16 KB、S4 64 KB、S5~S11 各 128 KB，合计 1024 KB。
 */
#include <stddef.h>
#include "bl_flash_map.h"

/* ==========================================================================
 * 扇区(页)表 —— 与 bl_config.h 的 BL_STATIC_ASSERT 互相校验
 * wrpBit = (1U << index)，对应 HAL 的 OB_WRP_Sector_n
 * ========================================================================== */
static const blFlashSector_t s_sectors[BL_CHIP_FLASH_SECTOR_CNT] = {
    {  0U, 0x08000000U,  16U * 1024U, BL_FLASH_SECTOR_CODE(0),  1U <<  0U },
    {  1U, 0x08004000U,  16U * 1024U, BL_FLASH_SECTOR_CODE(1),  1U <<  1U },
    {  2U, 0x08008000U,  16U * 1024U, BL_FLASH_SECTOR_CODE(2),  1U <<  2U },
    {  3U, 0x0800C000U,  16U * 1024U, BL_FLASH_SECTOR_CODE(3),  1U <<  3U },
    {  4U, 0x08010000U,  64U * 1024U, BL_FLASH_SECTOR_CODE(4),  1U <<  4U },
    {  5U, 0x08020000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(5),  1U <<  5U },
    {  6U, 0x08040000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(6),  1U <<  6U },
    {  7U, 0x08060000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(7),  1U <<  7U },
    {  8U, 0x08080000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(8),  1U <<  8U },
    {  9U, 0x080A0000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(9),  1U <<  9U },
    { 10U, 0x080C0000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(10), 1U << 10U },
    { 11U, 0x080E0000U, 128U * 1024U, BL_FLASH_SECTOR_CODE(11), 1U << 11U }
};

/* ==========================================================================
 * 分区表 —— writable=0 表示升级期间禁止写入
 *   BOOT 受 Option Byte (S0~S1) 保护；S4/S11 为预留扇区，同样禁止擦写。
 *   顺序必须与 blPartitionId_t 枚举、Flash 物理地址一致，且连续覆盖 1 MB。
 * ========================================================================== */
static const blPartition_t s_parts[BL_PARTITION_CNT] = {
    { BL_PART_BOOT,        "BOOT",      BL_BOOT_START_ADDR, BL_BOOT_SIZE,
      BL_BOOT_SECTOR_FIRST, BL_BOOT_SECTOR_LAST, 0U, 0U },
    { BL_PART_APP_INFO,    "APP_INFO",  BL_APP_INFO_ADDR,  BL_APP_INFO_SIZE,
      BL_APP_INFO_SECTOR,  BL_APP_INFO_SECTOR,  1U, 0U },
    { BL_PART_OTA_INFO,    "OTA_INFO",  BL_OTA_INFO_ADDR,  BL_OTA_INFO_SIZE,
      BL_OTA_INFO_SECTOR,  BL_OTA_INFO_SECTOR,  1U, 0U },
    { BL_PART_RESERVED_4,  "RESV_S4",  BL_RESERVED4_ADDR, BL_RESERVED4_SIZE,
      BL_RESERVED4_SECTOR, BL_RESERVED4_SECTOR, 0U, 0U },
    { BL_PART_APP,         "APP",       BL_APP_START_ADDR, BL_APP_MAX_SIZE,
      BL_APP_SECTOR_FIRST,  BL_APP_SECTOR_LAST,  1U, 0U },
    { BL_PART_OTA_BANK,    "OTA_BANK",  BL_OTA_START_ADDR, BL_OTA_BANK_SIZE,
      BL_OTA_SECTOR_FIRST,  BL_OTA_SECTOR_LAST,  1U, 0U },
    { BL_PART_RESERVED_11, "RESV_S11", BL_RESERVED11_ADDR, BL_RESERVED11_SIZE,
      BL_RESERVED11_SECTOR, BL_RESERVED11_SECTOR, 0U, 0U }
};

/* -------------------------------------------------------------------------- */
const blFlashSector_t *bl_flash_sector_table(uint8_t *count)
{
    if (count != NULL) {
        *count = (uint8_t)BL_CHIP_FLASH_SECTOR_CNT;
    }
    return &s_sectors[0];
}

/* -------------------------------------------------------------------------- */
const blFlashSector_t *bl_flash_sector_of(uint32_t addr)
{
    uint32_t i;

    for (i = 0U; i < BL_CHIP_FLASH_SECTOR_CNT; i++) {
        if ((addr >= s_sectors[i].base) &&
            (addr < (s_sectors[i].base + s_sectors[i].size))) {
            return &s_sectors[i];
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------- */
const blPartition_t *bl_flash_partition(blPartitionId_t id)
{
    if ((uint32_t)id >= (uint32_t)BL_PART_COUNT) {
        return NULL;
    }
    return &s_parts[(uint32_t)id];
}

/* -------------------------------------------------------------------------- */
blPartitionId_t bl_flash_partition_of(uint32_t addr)
{
    uint32_t i;

    for (i = 0U; i < BL_PARTITION_CNT; i++) {
        if ((addr >= s_parts[i].base) &&
            (addr < (s_parts[i].base + s_parts[i].size))) {
            return s_parts[i].id;
        }
    }
    return BL_PART_COUNT;
}

/* -------------------------------------------------------------------------- */
blMapResult_t bl_flash_make_erase_plan(uint32_t addr, uint32_t len, blErasePlan_t *plan)
{
    const blFlashSector_t *s;
    uint32_t end;
    uint32_t i;
    uint32_t bytes;

    if ((plan == NULL) || (len == 0U)) {
        return BL_MAP_ERR_PARAM;
    }
    s = bl_flash_sector_of(addr);
    if (s == NULL) {
        return BL_MAP_ERR_ADDR;
    }
    /* 擦除必须从扇区基地址开始 */
    if (addr != s->base) {
        return BL_MAP_ERR_ALIGN;
    }
    /* 用减法避免 addr + len 溢出 */
    if (len > ((BL_CHIP_FLASH_BASE + BL_CHIP_FLASH_SIZE) - addr)) {
        return BL_MAP_ERR_RANGE;
    }
    end = addr + len;

    bytes = 0U;
    for (i = s->index; i < BL_CHIP_FLASH_SECTOR_CNT; i++) {
        bytes += s_sectors[i].size;
        if ((s_sectors[i].base + s_sectors[i].size) >= end) {
            break;
        }
    }
    if (i >= BL_CHIP_FLASH_SECTOR_CNT) {
        return BL_MAP_ERR_RANGE;
    }

    plan->first    = (uint8_t)s->index;
    plan->last     = (uint8_t)i;
    plan->count    = (uint8_t)(i - s->index + 1U);
    plan->reserved = 0U;
    plan->base     = addr;
    plan->bytes    = bytes;
    return BL_MAP_OK;
}

/* -------------------------------------------------------------------------- */
blMapResult_t bl_flash_check_range(uint32_t addr, uint32_t len, blPartitionId_t id)
{
    const blPartition_t *p = bl_flash_partition(id);

    if ((p == NULL) || (len == 0U)) {
        return BL_MAP_ERR_PARAM;
    }
    if ((addr < p->base) || (addr >= (p->base + p->size))) {
        return BL_MAP_ERR_ADDR;
    }
    if (len > ((p->base + p->size) - addr)) {
        return BL_MAP_ERR_RANGE;
    }
    return BL_MAP_OK;
}

/* -------------------------------------------------------------------------- */
blMapResult_t bl_flash_map_self_check(void)
{
    uint32_t i;
    uint32_t addr;
    uint32_t total;
    const blFlashSector_t *s;
    const blPartition_t *p;

    /* 扇区表：连续、编码正确、总容量正确 */
    addr  = BL_CHIP_FLASH_BASE;
    total = 0U;
    for (i = 0U; i < BL_CHIP_FLASH_SECTOR_CNT; i++) {
        s = &s_sectors[i];
        if ((s->index != i) || (s->base != addr) || (s->size == 0U)) {
            return BL_MAP_ERR_TABLE;
        }
        if (s->halSector != BL_FLASH_SECTOR_CODE(i)) {
            return BL_MAP_ERR_TABLE;
        }
        if (s->wrpBit != (1UL << i)) {
            return BL_MAP_ERR_TABLE;
        }
        addr  += s->size;
        total += s->size;
    }
    if ((total != BL_CHIP_FLASH_SIZE) ||
        (addr != (BL_CHIP_FLASH_BASE + BL_CHIP_FLASH_SIZE))) {
        return BL_MAP_ERR_TABLE;
    }

    /* 分区表：顺序、连续无重叠、边界落在扇区边界 */
    addr = BL_CHIP_FLASH_BASE;
    for (i = 0U; i < BL_PARTITION_CNT; i++) {
        p = &s_parts[i];
        if (((uint32_t)p->id != i) || (p->base != addr) || (p->size == 0U)) {
            return BL_MAP_ERR_TABLE;
        }
        if ((p->sectorFirst > p->sectorLast) ||
            (p->sectorLast >= BL_CHIP_FLASH_SECTOR_CNT)) {
            return BL_MAP_ERR_TABLE;
        }
        if (p->base != s_sectors[p->sectorFirst].base) {
            return BL_MAP_ERR_TABLE;
        }
        if ((p->base + p->size) !=
            (s_sectors[p->sectorLast].base + s_sectors[p->sectorLast].size)) {
            return BL_MAP_ERR_TABLE;
        }
        addr += p->size;
    }
    if (addr != (BL_CHIP_FLASH_BASE + BL_CHIP_FLASH_SIZE)) {
        return BL_MAP_ERR_TABLE;
    }

    return BL_MAP_OK;
}
