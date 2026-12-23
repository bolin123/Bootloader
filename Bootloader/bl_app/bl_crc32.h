/**
 * @file    bl_crc32.h
 * @brief   CRC-32/MPEG-2 与 CRC-16/CCITT-FALSE（软件查表，与 mergeBin 同源）
 * @note    CRC-32/MPEG-2: poly=0x04C11DB7, init=0xFFFFFFFF, 无输入/输出反转, xorout=0
 *          自检向量 "123456789" -> 0x0376E6E7
 *          CRC-16/CCITT-FALSE: poly=0x1021, init=0xFFFF, xorout=0
 *          自检向量 "123456789" -> 0x29B1
 *          F103/F407 硬件 CRC 以 32 位字小端喂入，与本按字节 MSB-first 序列不等价，
 *          故统一使用本软件实现（方案 2.5.8）。
 */
#ifndef BL_CRC32_H
#define BL_CRC32_H

#include <stdint.h>
#include <stdbool.h>

/** 流式更新（初值传 0xFFFFFFFFU，可分段喂入） */
uint32_t bl_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len);

/** 一次性计算（内部使用 0xFFFFFFFFU 初值） */
uint32_t bl_crc32_calc(const uint8_t *data, uint32_t len);

/** CRC-16/CCITT-FALSE，用于 headCrc 与块级 CRC16 */
uint16_t bl_crc16_calc(const uint8_t *data, uint32_t len);

/** 上电自检，两个向量均通过返回 true */
bool bl_crc_self_test(void);

#endif /* BL_CRC32_H */
