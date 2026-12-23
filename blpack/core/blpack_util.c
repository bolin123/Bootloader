#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "blpack_util.h"

void bp_buf_free(bpBuf_t *buf)
{
    if ((buf != NULL) && (buf->data != NULL)) {
        free(buf->data);
        buf->data = NULL;
    }
    if (buf != NULL) {
        buf->len = 0U;
    }
}

void bp_errf(char *err, size_t errsz, const char *fmt, ...)
{
    va_list ap;

    if ((err == NULL) || (errsz == 0U) || (fmt == NULL)) {
        return;
    }
    va_start(ap, fmt);
    (void)vsnprintf(err, errsz, fmt, ap);
    va_end(ap);
}

bpStatus_t bp_file_read(const char *path, bpBuf_t *out, size_t maxLen,
                        char *err, size_t errsz)
{
    FILE *f;
    long  size;
    uint8_t *p;
    size_t got;

    if ((path == NULL) || (out == NULL)) {
        bp_errf(err, errsz, "文件读取参数为空");
        return BP_ERR_INPUT;
    }
    out->data = NULL;
    out->len  = 0U;

    f = fopen(path, "rb");
    if (f == NULL) {
        bp_errf(err, errsz, "无法打开输入文件: %s", path);
        return BP_ERR_INPUT;
    }
    if ((fseek(f, 0L, SEEK_END) != 0) || ((size = ftell(f)) < 0L)) {
        fclose(f);
        bp_errf(err, errsz, "无法获取文件长度: %s", path);
        return BP_ERR_INPUT;
    }
    rewind(f);
    if ((maxLen > 0U) && ((unsigned long)size > (unsigned long)maxLen)) {
        fclose(f);
        bp_errf(err, errsz, "文件 %s 长度 %ld 超过上限 %lu",
                path, size, (unsigned long)maxLen);
        return BP_ERR_INPUT;
    }
    p = (uint8_t *)malloc((size_t)size + 1U);
    if (p == NULL) {
        fclose(f);
        bp_errf(err, errsz, "内存分配失败");
        return BP_ERR_INPUT;
    }
    got = fread(p, 1U, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(p);
        bp_errf(err, errsz, "读取不完整: %s", path);
        return BP_ERR_INPUT;
    }
    p[size] = 0U;   /* 末尾哨兵，便于文本处理 */
    out->data = p;
    out->len  = (size_t)size;
    return BP_OK;
}

bpStatus_t bp_file_write_atomic(const char *path, const uint8_t *data, size_t len,
                                int force, char *err, size_t errsz)
{
    char tmp[1024];
    FILE *f;
    FILE *probe;
    size_t wrote;

    if ((path == NULL) || (data == NULL)) {
        bp_errf(err, errsz, "文件写入参数为空");
        return BP_ERR_OUTPUT;
    }
    if (strlen(path) + 5U >= sizeof(tmp)) {
        bp_errf(err, errsz, "输出路径过长: %s", path);
        return BP_ERR_OUTPUT;
    }
    (void)snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    if (!force) {
        probe = fopen(path, "rb");
        if (probe != NULL) {
            fclose(probe);
            bp_errf(err, errsz, "产物已存在（需 --force 覆盖）: %s", path);
            return BP_ERR_OUTPUT;
        }
    }

    f = fopen(tmp, "wb");
    if (f == NULL) {
        bp_errf(err, errsz, "无法创建临时文件: %s", tmp);
        return BP_ERR_OUTPUT;
    }
    wrote = (len > 0U) ? fwrite(data, 1U, len, f) : 0U;
    if (fclose(f) != 0) {
        (void)remove(tmp);
        bp_errf(err, errsz, "写入临时文件失败: %s", tmp);
        return BP_ERR_OUTPUT;
    }
    if (wrote != len) {
        (void)remove(tmp);
        bp_errf(err, errsz, "写入不完整: %s", tmp);
        return BP_ERR_OUTPUT;
    }
    if (force) {
        (void)remove(path);   /* Windows rename 不允许覆盖已存在目标 */
    }
    if (rename(tmp, path) != 0) {
        (void)remove(tmp);
        bp_errf(err, errsz, "无法重命名为: %s", path);
        return BP_ERR_OUTPUT;
    }
    return BP_OK;
}

bpStatus_t bp_path_join(char *dst, size_t dstsz, const char *dir, const char *name)
{
    size_t n;
    char sep = '/';

    if ((dst == NULL) || (dstsz == 0U) || (dir == NULL) || (name == NULL)) {
        return BP_ERR_USAGE;
    }
    n = strlen(dir);
    if ((n > 0U) && ((dir[n - 1U] == '/') || (dir[n - 1U] == '\\'))) {
        sep = '\0';
    }
    if (sep != '\0') {
        if (snprintf(dst, dstsz, "%s%c%s", dir, sep, name) >= (int)dstsz) {
            return BP_ERR_USAGE;
        }
    } else {
        if (snprintf(dst, dstsz, "%s%s", dir, name) >= (int)dstsz) {
            return BP_ERR_USAGE;
        }
    }
    return BP_OK;
}
