/**
 * @file    blpack_util.h
 * @brief   内核内部工具：文件读写、原子落盘、路径拼接、带格式错误消息
 * @note    纯 C99 标准库，无 POSIX / Windows 专有 API（除 remove/rename 的 C 标准语义）。
 */
#ifndef BLPACK_UTIL_H
#define BLPACK_UTIL_H

#include <stdint.h>
#include <stddef.h>
#include "blpack_error.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *data;
    size_t   len;
} bpBuf_t;

void bp_buf_free(bpBuf_t *buf);

/** 格式化错误消息到 err（可传 NULL/0 丢弃） */
void bp_errf(char *err, size_t errsz, const char *fmt, ...);

/** 整文件读入；maxLen>0 时超限直接失败，防止误读超大文件 */
bpStatus_t bp_file_read(const char *path, bpBuf_t *out, size_t maxLen,
                         char *err, size_t errsz);

/** 先写 <path>.tmp 再 rename；force=0 且目标已存在则失败 */
bpStatus_t bp_file_write_atomic(const char *path, const uint8_t *data, size_t len,
                                int force, char *err, size_t errsz);

/** 拼接目录 + 文件名（自动补 '/' 或 '\\'） */
bpStatus_t bp_path_join(char *dst, size_t dstsz, const char *dir, const char *name);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_UTIL_H */
