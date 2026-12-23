#include <stdio.h>
#include <string.h>
#include "blpack_boot.h"
#include "blpack_image.h"
#include "blpack_util.h"

static bool cfg_region_is_blank(const uint8_t *p)
{
    uint32_t i;
    for (i = 0U; i < BP_NODE_ID_CFG_SIZE; i++) {
        if (p[i] != 0xFFU) {
            return false;
        }
    }
    return true;
}

bpStatus_t bp_boot_inject_buf(uint8_t *buf, size_t len, bpPlatform_t plat,
                              uint8_t nodeId, char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    uint32_t off;
    uint8_t *p;
    uint8_t magic[4];
    int i;

    if ((pi == NULL) || (buf == NULL)) {
        bp_errf(err, errsz, "boot-inject-buf 参数不合法（平台或缓冲区）");
        return BP_ERR_USAGE;
    }
    if ((nodeId < BP_NODE_ID_MIN) || (nodeId > BP_NODE_ID_MAX)) {
        bp_errf(err, errsz, "nodeId 不在 1~8 范围");
        return BP_ERR_META;
    }
    /* bin 长度必须严格等于 bootSize，否则注入偏移无意义 */
    if (len != (size_t)pi->bootSize) {
        bp_errf(err, errsz, "Bootloader 长度 %lu != %s 的 bootSize %lu",
                (unsigned long)len, pi->key, (unsigned long)pi->bootSize);
        return BP_ERR_INPUT;
    }

    off = bp_platform_cfg_offset(plat);
    p = &buf[off];
    if (!cfg_region_is_blank(p) &&
        (bp_get_u32le(p) != BP_NODE_ID_MAGIC)) {
        bp_errf(err, errsz,
                "注入区(偏移 0x%04lX)已被代码/常量占用，Keil 分散加载须保留 8 B",
                (unsigned long)off);
        return BP_ERR_INJECT;
    }

    bp_put_u32le(magic, BP_NODE_ID_MAGIC);
    for (i = 0; i < 4; i++) {
        p[i] = magic[i];
    }
    p[4] = nodeId;
    p[5] = 0xFFU;
    p[6] = 0xFFU;
    p[7] = 0xFFU;
    return BP_OK;
}

bpStatus_t bp_boot_inject(const char *inPath, const char *outPath,
                           bpPlatform_t plat, uint8_t nodeId, int force,
                           char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    bpBuf_t in = { NULL, 0U };
    bpStatus_t st;

    if ((pi == NULL) || (inPath == NULL) || (outPath == NULL)) {
        bp_errf(err, errsz, "boot-inject 参数不合法（平台或路径）");
        return BP_ERR_USAGE;
    }

    st = bp_file_read(inPath, &in, 0U, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    st = bp_boot_inject_buf(in.data, in.len, plat, nodeId, err, errsz);
    if (st != BP_OK) {
        bp_buf_free(&in);
        return st;
    }

    st = bp_file_write_atomic(outPath, in.data, in.len, force, err, errsz);
    bp_buf_free(&in);
    if (st != BP_OK) {
        return st;
    }

    /* 回读校验：magic / nodeId / 其余字节不变 */
    {
        uint8_t got;
        st = bp_boot_read_node(outPath, plat, &got, err, errsz);
        if (st != BP_OK) {
            (void)remove(outPath);
            return BP_ERR_VERIFY;
        }
        if (got != nodeId) {
            (void)remove(outPath);
            bp_errf(err, errsz, "注入回读 nodeId=%u 与期望 %u 不符",
                    (unsigned)got, (unsigned)nodeId);
            return BP_ERR_VERIFY;
        }
    }
    return BP_OK;
}

bpStatus_t bp_boot_read_node(const char *path, bpPlatform_t plat,
                             uint8_t *nodeId, char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    bpBuf_t in = { NULL, 0U };
    bpStatus_t st;
    uint32_t off;
    const uint8_t *p;

    if ((pi == NULL) || (path == NULL) || (nodeId == NULL)) {
        bp_errf(err, errsz, "boot-read 参数不合法");
        return BP_ERR_USAGE;
    }
    st = bp_file_read(path, &in, 0U, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    off = bp_platform_cfg_offset(plat);
    if (in.len < (size_t)(off + BP_NODE_ID_CFG_SIZE)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "镜像过短，读不到 0x%08lX 处的 nodeId 配置",
                (unsigned long)pi->nodeCfgAddr);
        return BP_ERR_INPUT;
    }
    p = &in.data[off];
    if (bp_get_u32le(p) != BP_NODE_ID_MAGIC) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "镜像 offset 0x%04lX 处 magic 不是 'BLND'(0x424C4E44)",
                (unsigned long)off);
        return BP_ERR_INJECT;
    }
    *nodeId = p[4];
    bp_buf_free(&in);
    return BP_OK;
}
