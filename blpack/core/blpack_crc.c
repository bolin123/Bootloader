/**
 * @file    blpack_crc.c
 * @brief   CRC-32/MPEG-2 查表法 + CRC-16/CCITT-FALSE（运行时建表 1 KB）
 * @note    与 bl_app/bl_crc32.c 逐行同构，仅函数前缀改为 bp_，便于 PC 侧独立编译。
 */
#include "blpack_crc.h"

static uint32_t s_tbl[256];
static bool     s_tblReady;

static void bp_crc32_build_table(void)
{
    uint32_t i, k, c;

    for (i = 0U; i < 256U; i++) {
        c = i << 24U;
        for (k = 0U; k < 8U; k++) {
            c = ((c & 0x80000000UL) != 0U) ? ((c << 1U) ^ BP_CRC32_POLY) : (c << 1U);
        }
        s_tbl[i] = c;
    }
    s_tblReady = true;
}

uint32_t bp_crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    size_t i;

    if (!s_tblReady) {
        bp_crc32_build_table();
    }
    for (i = 0U; i < len; i++) {
        crc = (crc << 8U) ^ s_tbl[((crc >> 24U) ^ (uint32_t)data[i]) & 0xFFU];
    }
    return crc;
}

uint32_t bp_crc32_calc(const uint8_t *data, size_t len)
{
    return bp_crc32_update(BP_CRC32_INIT, data, len);
}

uint16_t bp_crc16_calc(const uint8_t *data, size_t len)
{
    uint16_t crc = (uint16_t)BP_CRC16_INIT;
    size_t   i;
    uint8_t  k;

    for (i = 0U; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8U);
        for (k = 0U; k < 8U; k++) {
            crc = ((crc & 0x8000U) != 0U) ? (uint16_t)((crc << 1U) ^ BP_CRC16_POLY)
                                          : (uint16_t)(crc << 1U);
        }
    }
    return crc;
}

bool bp_crc_self_test(void)
{
    static const uint8_t vec[] = { '1','2','3','4','5','6','7','8','9' };

    return (bp_crc32_calc(vec, sizeof(vec)) == 0x0376E6E7UL) &&
           (bp_crc16_calc(vec, sizeof(vec)) == 0x29B1U);
}
