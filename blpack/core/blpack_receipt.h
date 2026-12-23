/**
 * @file    blpack_receipt.h
 * @brief   _pack_receipt.txt 人类可读回执（不进上位机，U-02）
 */
#ifndef BLPACK_RECEIPT_H
#define BLPACK_RECEIPT_H

#include "blpack_error.h"
#include "blpack_packer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BP_TOOL_VERSION   "blpack 1.0.0"

/** 回执落盘；内容含元数据、CRC、输入文件名、时间戳、产物清单 */
bpStatus_t bp_receipt_write(const char *path, const bpPackOpt_t *opt,
                             const bpPackResult_t *res, int force,
                             char *err, size_t errsz);

/** 生成回执文本到 buf（便于 GUI 直接展示 / 测试核对） */
void bp_receipt_format(char *buf, size_t bufsz, const bpPackOpt_t *opt,
                       const bpPackResult_t *res, const char *stamp);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_RECEIPT_H */
