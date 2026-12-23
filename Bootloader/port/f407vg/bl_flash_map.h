/**
 * @file    bl_flash_map.h
 * @brief   STM32F407VGT6 Flash 分区表 / 扇区(页)表查询接口
 * @note    本文件仅依赖 bl_config.h + stdint.h，不依赖 HAL，可在 PC 上单独编译做单元验证。
 *          bl_port.c 的 bl_flash_erase()/bl_flash_read()/bl_flash_write() 直接调用本模块。
 *          bl_flash_prog_gran() / bl_flash_erase_gran() 由 bl_port.c 实现（bl_port.h 契约）。
 */
#ifndef BL_FLASH_MAP_H
#define BL_FLASH_MAP_H

#include "bl_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 扇区(页)表只读访问；count 可为 NULL */
const blFlashSector_t *bl_flash_sector_table(uint8_t *count);

/** 按地址查扇区；越界返回 NULL */
const blFlashSector_t *bl_flash_sector_of(uint32_t addr);

/** 按分区 ID 取分区描述；非法 ID 返回 NULL */
const blPartition_t *bl_flash_partition(blPartitionId_t id);

/** 按地址查所属分区；不在任何分区返回 BL_PART_COUNT */
blPartitionId_t bl_flash_partition_of(uint32_t addr);

/**
 * 生成擦除计划：addr 必须落在扇区基地址，len 向上取整到扇区边界。
 * 用于 bl_port.c 的 bl_flash_erase() 与 bl_core_copy_image() 的 APP 区擦除。
 */
blMapResult_t bl_flash_make_erase_plan(uint32_t addr, uint32_t len, blErasePlan_t *plan);

/** 检查 [addr, addr+len) 是否完整落在指定分区内 */
blMapResult_t bl_flash_check_range(uint32_t addr, uint32_t len, blPartitionId_t id);

/** 上电自检：扇区表连续性、分区边界对齐、无重叠、总容量 */
blMapResult_t bl_flash_map_self_check(void);

#ifdef __cplusplus
}
#endif

#endif /* BL_FLASH_MAP_H */
