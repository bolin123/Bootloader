/**
 * @file    blpack_error.h
 * @brief   打包工具统一错误码（同时用作 CLI 进程退出码）
 * @note    方案 v1.0 §7。非零退出码便于量产脚本按码分支。
 */
#ifndef BLPACK_ERROR_H
#define BLPACK_ERROR_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BP_OK           = 0,   /* 成功 */
    BP_ERR_USAGE    = 2,   /* 参数/用法错 */
    BP_ERR_INPUT    = 3,   /* 输入文件不存在/读失败/长度非法 */
    BP_ERR_META     = 4,   /* 元数据非法：nodeId/devType/flags/平台 */
    BP_ERR_CRC      = 5,   /* CRC 或长度不一致 */
    BP_ERR_INJECT   = 6,   /* 注入区被占用/已有非法 magic */
    BP_ERR_VERIFY   = 7,   /* 产物回读/校验失败 */
    BP_ERR_OUTPUT   = 8    /* 输出写入失败 */
} bpStatus_t;

/** 错误码的中文短文本 */
const char *bp_status_text(bpStatus_t st);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_ERROR_H */
