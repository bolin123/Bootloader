/**
 * @file    blpack_merge.h
 * @brief   生产烧录合并镜像：Bootloader(含 nodeId) + APP_INFO(A/B 槽头) + APP 区
 * @note    从 Flash 基址 0x08000000 起始的连续 bin，量产烧录器一次烧录即可上电跑 APP。
 *          关键：bl_core_jump() 只有读到有效 APP_INFO 头才跳 APP，故合并镜像
 *          必须同时写入 A/B 槽 36 B 头，不能只把两段 bin 拼起来。
 *          布局全部由 blpack_platform 参数推导，不硬编地址（F103 为推导值）。
 */
#ifndef BLPACK_MERGE_H
#define BLPACK_MERGE_H

#include <stdint.h>
#include <stddef.h>
#include "blpack_error.h"
#include "blpack_image.h"
#include "blpack_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bpPlatform_t plat;
    uint8_t       nodeId;      /* 1~8，Boot 注入区 / A槽头 / B槽头 / 表单 四处同源 */
    bpMeta_t      meta;       /* metaGiven=1 时生效；nodeId 字段被上面的 nodeId 覆盖 */
    int           metaGiven;  /* 1 = 显式给了 devtype+ver（裸 APP bin 必填）；
                                 0 = 从升级包头取（仅当 appPath 为升级包时合法） */
    const char   *bootPath;   /* 原始 Bootloader bin，长度须 == bootSize */
    const char   *appPath;    /* 裸 APP bin 或已有升级包 FW_DT*.bin（按 magic 'OTAA' 自动识别） */
    const char   *outPath;   /* 合并镜像输出文件路径 */
    int           force;     /* 允许覆盖已存在产物 */
    int           fullChip;   /* 1 = 输出整个 flashSize；0 = 只到 APP 区末 */
} bpMergeOpt_t;

/** 合并镜像几何（全部为相对 flashBase 的偏移） */
typedef struct {
    uint32_t flashSize;
    uint32_t bootSize;
    uint32_t appInfoBase;    /* 平台表 appInfoOffset（相对 flashBase） */
    uint32_t appInfoSize;    /* 平台表 appInfoSize，不再由 appOffset-bootSize 推导 */
    uint32_t slotSize;       /* = appInfoSize / 2（A/B 双槽） */
    uint32_t slotA;
    uint32_t slotB;
    uint32_t appOffset;      /* = loadAddr - flashBase */
    uint32_t appMax;
    uint32_t imageMin;       /* = appOffset + appMax，默认输出长度 */
    uint32_t cfgOffset;      /* = bootSize - 8 */
} bpGeom_t;

typedef struct {
    char     path[1024];
    char     receipt[1024];
    uint32_t imageSize;
    uint32_t bootCrc32;      /* 注入后 Boot 区 CRC32，供回执留档 */
    uint32_t fwSize;
    uint32_t fwCrc32;
    uint16_t headCrc;
    uint8_t  nodeId;
    bpHead_t head;           /* 写入 A/B 槽的头 */
    int      fromPackage;    /* APP 输入是否为升级包 */
    bpGeom_t geom;
} bpMergeResult_t;

/** 已有合并镜像的逐项回读报告 */
typedef struct {
    char     path[1024];
    uint32_t imageSize;
    uint32_t bootCrc32;
    uint32_t fwCrcRecalc;
    uint16_t headCrcRecalc;
    uint8_t  nodeId;         /* Boot 注入区读回值 */
    bpHead_t head;           /* A 槽头 */
    bpGeom_t geom;
} bpMergeReport_t;

/** 按平台参数推导合并镜像几何 */
void bp_merge_geometry(bpPlatform_t plat, bpGeom_t *g);

/** 生成合并镜像 + 回执 + 输出自检（失败不产半成品） */
bpStatus_t bp_merge(const bpMergeOpt_t *opt, bpMergeResult_t *res,
                    char *err, size_t errsz);

/**
 * 回读校验已有合并镜像。nodeIdExpect=0 表示不指定期望值（只做内部一致性）。
 * 逐项核对：长度、Boot 注入区 magic/nodeId、A/B 槽头与 headCrc、APP 区 CRC32、
 * 所有空洞区全 0xFF。
 */
bpStatus_t bp_merge_verify(const char *path, bpPlatform_t plat,
                           uint8_t nodeIdExpect, bpMergeReport_t *rep,
                           char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_MERGE_H */
