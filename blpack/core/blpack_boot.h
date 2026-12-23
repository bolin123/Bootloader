/**
 * @file    blpack_boot.h
 * @brief   Bootloader 镜像 nodeId 出厂固化（D-03）
 * @note    方案 v1.0 §5。在偏移 bootSize - BP_NODE_ID_CFG_SIZE(8) 注入
 *          { magic 0x424C4E44 小端, nodeId, 0xFF, 0xFF, 0xFF }。
 *          该 8 B 须由 Keil 分散加载保留；注入前必须全 0xFF 或已有合法 magic。
 *          偏移由平台表 bootSize 推算，禁止硬编 0xFFFC（P5 联调 P0 阻断项）。
 */
#ifndef BLPACK_BOOT_H
#define BLPACK_BOOT_H

#include <stdint.h>
#include "blpack_error.h"
#include "blpack_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

bpStatus_t bp_boot_inject(const char *inPath, const char *outPath,
                           bpPlatform_t plat, uint8_t nodeId, int force,
                           char *err, size_t errsz);

/** 内存版注入：buf 长度须 == bootSize；供 bp_merge() 直接组装合并镜像。
    返回 BP_ERR_INJECT 表示注入区被代码/常量占用（既非全 FF 也非合法 'BLND'）。 */
bpStatus_t bp_boot_inject_buf(uint8_t *buf, size_t len, bpPlatform_t plat,
                              uint8_t nodeId, char *err, size_t errsz);

/** 从已注入的镜像读回 nodeId；magic 非法返回 BP_ERR_INJECT */
bpStatus_t bp_boot_read_node(const char *path, bpPlatform_t plat,
                             uint8_t *nodeId, char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_BOOT_H */
