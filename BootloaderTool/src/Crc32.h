/**
 * @file    Crc32.h
 * @brief   CRC-32/MPEG-2 + CRC-16/CCITT-FALSE（与 bl_crc32.c 同源）
 * @note    方案 v1.0 §5.6。纯 C++、不依赖 Qt，便于 PC 侧单测。
 */
#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>
#include <stddef.h>

#define CRC32_MPEG2_INIT   0xFFFFFFFFUL
#define CRC16_CCITT_INIT   0xFFFFU

void     crc32InitTable(void);                     /* 运行时建 1 KB 表，幂等 */
uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len);
uint32_t crc32Calc(const uint8_t *data, size_t len);
uint16_t crc16Calc(const uint8_t *data, size_t len);

/** 自检：CRC32("123456789")==0x0376E6E7，CRC16==0x29B1 */
bool     crcSelfTest(void);

#endif /* CRC32_H */
