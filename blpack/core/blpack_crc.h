/**
 * @file    blpack_crc.h
 * @brief   CRC-32/MPEG-2 + CRC-16/CCITT-FALSE（与 MCU / 上位机三方同源）
 * @note    方案 v1.0 §4.2。算法与 bl_app/bl_crc32.c、BootloaderTool/src/Crc32.cpp 一致：
 *          CRC32 poly=0x04C11DB7 init=0xFFFFFFFF 无反射 xorout=0，自检 0x0376E6E7
 *          CRC16 poly=0x1021    init=0xFFFF     无反射 xorout=0，自检 0x29B1
 *          纯 C99，不依赖 Qt / HAL / 平台 SDK。
 */
#ifndef BLPACK_CRC_H
#define BLPACK_CRC_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define BP_CRC32_INIT   0xFFFFFFFFUL
#define BP_CRC16_INIT   0xFFFFU
#define BP_CRC32_POLY   0x04C11DB7UL
#define BP_CRC16_POLY   0x1021U

/** 流式更新（初值传 BP_CRC32_INIT，可分段喂入） */
uint32_t bp_crc32_update(uint32_t crc, const uint8_t *data, size_t len);

/** 一次性计算 CRC-32/MPEG-2 */
uint32_t bp_crc32_calc(const uint8_t *data, size_t len);

/** 一次性计算 CRC-16/CCITT-FALSE（headCrc / BlockCrc16） */
uint16_t bp_crc16_calc(const uint8_t *data, size_t len);

/** 上电/启动自检："123456789" -> 0x0376E6E7 / 0x29B1 */
bool bp_crc_self_test(void);

#endif /* BLPACK_CRC_H */
