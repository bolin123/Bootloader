/**
 * @file    blpack_platform.h
 * @brief   双平台参数表（方案 v1.0 §5）
 * @note    F407 取值自 port/f407vg/bl_config.h；F103 取值自 BootloaderTool/src/ProtoDefs.h
 *          与方案 2.2.1，其中 nodeCfgAddr=0x08007FF8 为 bootSize-8 推导值，
 *          待 port/f103rc/ 落地后确认。
 */
#ifndef BLPACK_PLATFORM_H
#define BLPACK_PLATFORM_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BP_PLAT_F407VG = 0,
    BP_PLAT_F103RC = 1,
    BP_PLAT_COUNT  = 2,   /* 传入 bp_verify 时表示「不做平台比对」 */
    BP_PLAT_NONE   = -1
} bpPlatform_t;

typedef struct {
    const char *key;          /* CLI 名：f407vg / f103rc */
    const char *chip;         /* 型号全称 */
    uint32_t flashBase;
    uint32_t flashSize;
    uint32_t bootSize;        /* Bootloader 区大小 */
    uint32_t appInfoOffset;   /* APP_INFO 区相对 flashBase 的偏移 */
    uint32_t appInfoSize;     /* APP_INFO 区大小（A/B 槽各占一半） */
    uint32_t loadAddr;        /* APP 起始地址 */
    uint32_t appMax;          /* fwSize 上限 */
    uint32_t nodeCfgAddr;      /* blNodeCfg_t 绝对地址 = flashBase + bootSize - 8 */
} bpPlatformInfo_t;

bool bp_platform_parse(const char *key, bpPlatform_t *out);
const bpPlatformInfo_t *bp_platform_info(bpPlatform_t p);

/** 注入相对偏移 = bootSize - BP_NODE_ID_CFG_SIZE（不得硬编 0xFFFC） */
uint32_t bp_platform_cfg_offset(bpPlatform_t p);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_PLATFORM_H */
