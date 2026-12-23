/**
 * @file    Crc32.cpp
 * @brief   CRC-32/MPEG-2 查表法与 CRC-16/CCITT-FALSE 实现
 * @note    与 MCU 侧 bl_app/bl_crc32.c 使用相同多项式与初值：
 *          CRC32: poly=0x04C11DB7, init=0xFFFFFFFF, 不反转, xorout=0
 *          CRC16: poly=0x1021, init=0xFFFF, 不反转（CCITT-FALSE）
 */
#include <string.h>
#include "Crc32.h"

static uint32_t s_table[256];
static bool     s_ready = false;

void crc32InitTable(void)
{
    uint32_t i;
    if (s_ready) {
        return;
    }
    for (i = 0U; i < 256U; i++) {
        uint32_t c = i << 24U;
        uint8_t  k;
        for (k = 0U; k < 8U; k++) {
            c = ((c & 0x80000000UL) != 0U) ? ((c << 1U) ^ 0x04C11DB7UL) : (c << 1U);
        }
        s_table[i] = c;
    }
    s_ready = true;
}

uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len)
{
    size_t i;
    crc32InitTable();
    for (i = 0U; i < len; i++) {
        crc = (crc << 8U) ^ s_table[((crc >> 24U) ^ data[i]) & 0xFFU];
    }
    return crc;
}

uint32_t crc32Calc(const uint8_t *data, size_t len)
{
    return crc32Update(CRC32_MPEG2_INIT, data, len);
}

uint16_t crc16Calc(const uint8_t *data, size_t len)
{
    uint16_t crc = CRC16_CCITT_INIT;
    size_t   i;
    uint8_t  k;
    for (i = 0U; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8U);
        for (k = 0U; k < 8U; k++) {
            crc = ((crc & 0x8000U) != 0U) ? (uint16_t)((crc << 1U) ^ 0x1021U)
                                          : (uint16_t)(crc << 1U);
        }
    }
    return crc;
}

bool crcSelfTest(void)
{
    static const uint8_t vec[] = { '1','2','3','4','5','6','7','8','9' };
    return (crc32Calc(vec, sizeof(vec)) == 0x0376E6E7UL) &&
           (crc16Calc(vec, sizeof(vec)) == 0x29B1U);
}
