/**
 * @file    bl_crc32.c
 * @brief   CRC-32/MPEG-2（运行时生成 256 项查表）+ CRC-16/CCITT-FALSE
 * @note    运行时建表占 1 KB RAM，避免手写 256 项常量表；算法与上位机静态表完全一致。
 */
#include "bl_crc32.h"

#define BL_CRC32_POLY   0x04C11DB7UL
#define BL_CRC32_INIT   0xFFFFFFFFUL
#define BL_CRC16_POLY   0x1021U
#define BL_CRC16_INIT   0xFFFFU

static uint32_t s_tbl[256];
static bool     s_tblReady;

static void bl_crc32_build_table(void)
{
    uint32_t i, k, c;

    for (i = 0U; i < 256U; i++) {
        c = i << 24U;
        for (k = 0U; k < 8U; k++) {
            c = ((c & 0x80000000UL) != 0U) ? ((c << 1U) ^ BL_CRC32_POLY) : (c << 1U);
        }
        s_tbl[i] = c;
    }
    s_tblReady = true;
}

uint32_t bl_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len)
{
    uint32_t i;

    if (!s_tblReady) {
        bl_crc32_build_table();
    }
    for (i = 0U; i < len; i++) {
        crc = (crc << 8U) ^ s_tbl[((crc >> 24U) ^ (uint32_t)data[i]) & 0xFFU];
    }
    return crc;
}

uint32_t bl_crc32_calc(const uint8_t *data, uint32_t len)
{
    return bl_crc32_update(BL_CRC32_INIT, data, len);
}

uint16_t bl_crc16_calc(const uint8_t *data, uint32_t len)
{
    uint16_t crc = BL_CRC16_INIT;
    uint32_t i;
    uint8_t  k;

    for (i = 0U; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8U);
        for (k = 0U; k < 8U; k++) {
            crc = ((crc & 0x8000U) != 0U) ? (uint16_t)((crc << 1U) ^ BL_CRC16_POLY)
                                          : (uint16_t)(crc << 1U);
        }
    }
    return crc;
}

bool bl_crc_self_test(void)
{
    static const uint8_t vec[] = "123456789";   /* 9 字节，不含结尾 '\0' */

    return (bl_crc32_calc(vec, 9U) == 0x0376E6E7UL) &&
           (bl_crc16_calc(vec, 9U) == 0x29B1U);
}
