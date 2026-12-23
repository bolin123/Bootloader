#include <stdio.h>
#include <string.h>
#include "blpack_verifier.h"
#include "blpack_crc.h"
#include "blpack_util.h"

bpStatus_t bp_verify(const char *path, bpPlatform_t plat,
                     bpVerifyReport_t *rep, char *err, size_t errsz)
{
    bpBuf_t file = { NULL, 0U };
    bpStatus_t st;
    const uint8_t *h;
    uint32_t crc;

    if ((path == NULL) || (rep == NULL)) {
        bp_errf(err, errsz, "verify 参数为空");
        return BP_ERR_USAGE;
    }
    memset(rep, 0, sizeof(*rep));
    (void)snprintf(rep->path, sizeof(rep->path), "%s", path);

    st = bp_file_read(path, &file, 2UL * 1024UL * 1024UL, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    rep->fileSize = (uint32_t)file.len;
    if (file.len < (size_t)BP_IMAGE_HEAD_SIZE) {
        bp_buf_free(&file);
        bp_errf(err, errsz, "文件过短，不是合法的合并包");
        return BP_ERR_INPUT;
    }
    h = file.data;

    /* 1. 头整体校验（与 FirmwarePackage::load 前半段等价） */
    st = bp_head_check(h, plat, err, errsz);
    if (st != BP_OK) {
        bp_buf_free(&file);
        return st;
    }
    bp_head_unpack(h, &rep->head);
    rep->headCrcRecalc = bp_head_crc(h);

    /* 2. fwSize 与文件长度一致性 */
    if ((rep->head.fwSize == 0U) ||
        ((uint32_t)file.len != BP_IMAGE_HEAD_SIZE + rep->head.fwSize)) {
        bp_buf_free(&file);
        bp_errf(err, errsz, "fwSize 与文件长度不一致或未按 8 字节对齐");
        return BP_ERR_CRC;
    }

    /* 3. 固件 CRC32（不含头） */
    crc = bp_crc32_calc(&file.data[BP_IMAGE_HEAD_SIZE], (size_t)rep->head.fwSize);
    rep->fwCrcRecalc = crc;
    bp_buf_free(&file);
    if (crc != rep->head.fwCrc32) {
        bp_errf(err, errsz, "固件 CRC32 不一致: 头=0x%08lX 重算=0x%08lX",
                (unsigned long)rep->head.fwCrc32, (unsigned long)crc);
        return BP_ERR_CRC;
    }
    return BP_OK;
}
