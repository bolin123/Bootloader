#include <stdio.h>
#include <string.h>
#include "blpack_image.h"
#include "blpack_crc.h"

static void bp_set_err(char *err, size_t errsz, const char *msg)
{
    if ((err != NULL) && (errsz > 0U)) {
        (void)snprintf(err, errsz, "%s", msg);
    }
}

void bp_put_u16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8U);
}

void bp_put_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v);
    p[1] = (uint8_t)(v >> 8U);
    p[2] = (uint8_t)(v >> 16U);
    p[3] = (uint8_t)(v >> 24U);
}

uint16_t bp_get_u16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

uint32_t bp_get_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

uint16_t bp_head_crc(const uint8_t head[BP_IMAGE_HEAD_SIZE])
{
    uint8_t tmp[BP_IMAGE_HEAD_SIZE];

    memcpy(tmp, head, sizeof(tmp));
    tmp[BP_OFF_HEADCRC]     = 0U;
    tmp[BP_OFF_HEADCRC + 1U] = 0U;
    return bp_crc16_calc(tmp, sizeof(tmp));
}

void bp_head_build(uint8_t head[BP_IMAGE_HEAD_SIZE], const bpMeta_t *meta,
                   uint32_t fwSize, uint32_t fwCrc32, uint32_t loadAddr)
{
    memset(head, 0, BP_IMAGE_HEAD_SIZE);
    bp_put_u32le(&head[BP_OFF_MAGIC],    BP_IMAGE_MAGIC);
    bp_put_u16le(&head[BP_OFF_HEADSIZE], (uint16_t)BP_IMAGE_HEAD_SIZE);
    bp_put_u16le(&head[BP_OFF_HEADCRC],  0U);
    bp_put_u32le(&head[BP_OFF_FWSIZE],   fwSize);
    bp_put_u32le(&head[BP_OFF_FWCRC32],  fwCrc32);
    bp_put_u32le(&head[BP_OFF_LOADADDR], loadAddr);
    bp_put_u16le(&head[BP_OFF_DEVTYPE],  meta->devType);
    head[BP_OFF_NODEID]   = meta->nodeId;
    head[BP_OFF_HWVER]    = meta->hwVer;
    head[BP_OFF_VERMAJOR] = meta->verMajor;
    head[BP_OFF_VERMINOR] = meta->verMinor;
    head[BP_OFF_RESERVED0] = 0U;   /* 两位版本号，无 build 字段 */
    head[BP_OFF_RESERVED]  = 0U;
    bp_put_u32le(&head[BP_OFF_SN],    meta->sn);
    bp_put_u32le(&head[BP_OFF_FLAGS], meta->flags);
    bp_put_u16le(&head[BP_OFF_HEADCRC], bp_head_crc(head));
}

void bp_head_unpack(const uint8_t head[BP_IMAGE_HEAD_SIZE], bpHead_t *out)
{
    memset(out, 0, sizeof(*out));
    out->magic    = bp_get_u32le(&head[BP_OFF_MAGIC]);
    out->headSize = bp_get_u16le(&head[BP_OFF_HEADSIZE]);
    out->headCrc  = bp_get_u16le(&head[BP_OFF_HEADCRC]);
    out->fwSize   = bp_get_u32le(&head[BP_OFF_FWSIZE]);
    out->fwCrc32  = bp_get_u32le(&head[BP_OFF_FWCRC32]);
    out->loadAddr = bp_get_u32le(&head[BP_OFF_LOADADDR]);
    out->devType  = bp_get_u16le(&head[BP_OFF_DEVTYPE]);
    out->nodeId   = head[BP_OFF_NODEID];
    out->hwVer    = head[BP_OFF_HWVER];
    out->verMajor = head[BP_OFF_VERMAJOR];
    out->verMinor = head[BP_OFF_VERMINOR];
    out->reserved0 = head[BP_OFF_RESERVED0];  /* 兼容旧包，不参与版本号 */
    out->reserved  = head[BP_OFF_RESERVED];
    out->sn       = bp_get_u32le(&head[BP_OFF_SN]);
    out->flags    = bp_get_u32le(&head[BP_OFF_FLAGS]);
}

bpStatus_t bp_meta_check(const bpMeta_t *meta, char *err, size_t errsz)
{
    if (meta == NULL) {
        bp_set_err(err, errsz, "元数据为空");
        return BP_ERR_META;
    }
    if ((meta->nodeId < BP_NODE_ID_MIN) || (meta->nodeId > BP_NODE_ID_MAX)) {
        bp_set_err(err, errsz, "nodeId 不在 1~8 范围");
        return BP_ERR_META;
    }
    /* devType 为 uint16_t，下界 0 由无符号类型保证，只校验上界避免恒假比较 */
    if (meta->devType > BP_DEVTYPE_MAX) {
        bp_set_err(err, errsz, "devType 不在 0~12 范围（1~12 为有效型号，0 为通配）");
        return BP_ERR_META;
    }
    if ((meta->flags & BP_FLAG_SIGNED) != 0U) {
        bp_set_err(err, errsz, "flags.bit2(SIGNED) 必须为 0（R-06 无签名）");
        return BP_ERR_META;
    }
    if ((meta->flags & BP_FLAG_VALID) == 0U) {
        bp_set_err(err, errsz, "flags.bit0(VALID) 必须为 1");
        return BP_ERR_META;
    }
    return BP_OK;
}

bpStatus_t bp_head_check(const uint8_t head[BP_IMAGE_HEAD_SIZE], bpPlatform_t plat,
                         char *err, size_t errsz)
{
    bpHead_t h;
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    uint32_t appMax;
    char buf[160];

    bp_head_unpack(head, &h);

    if ((h.magic != BP_IMAGE_MAGIC) || (h.headSize != (uint16_t)BP_IMAGE_HEAD_SIZE)) {
        bp_set_err(err, errsz, "镜像头 magic/headSize 不匹配");
        return BP_ERR_CRC;
    }
    if (h.headCrc != bp_head_crc(head)) {
        bp_set_err(err, errsz, "镜像头 headCrc 校验失败");
        return BP_ERR_CRC;
    }
    if ((h.nodeId < BP_NODE_ID_MIN) || (h.nodeId > BP_NODE_ID_MAX)) {
        (void)snprintf(buf, sizeof(buf), "头内 nodeId=%u 不在 1~8 范围", (unsigned)h.nodeId);
        bp_set_err(err, errsz, buf);
        return BP_ERR_META;
    }
    if (h.devType > BP_DEVTYPE_MAX) {
        (void)snprintf(buf, sizeof(buf), "头内 devType=%u 不在 0~12 范围", (unsigned)h.devType);
        bp_set_err(err, errsz, buf);
        return BP_ERR_META;
    }
    if ((h.flags & BP_FLAG_SIGNED) != 0U) {
        bp_set_err(err, errsz, "头内 flags.bit2(SIGNED) 必须为 0");
        return BP_ERR_META;
    }
    if ((h.flags & BP_FLAG_VALID) == 0U) {
        bp_set_err(err, errsz, "头内 flags.bit0(VALID) 必须为 1");
        return BP_ERR_META;
    }

    if (pi != NULL) {
        if (h.loadAddr != pi->loadAddr) {
            (void)snprintf(buf, sizeof(buf),
                           "loadAddr=0x%08lX 与 %s 的 0x%08lX 不符",
                           (unsigned long)h.loadAddr, pi->key, (unsigned long)pi->loadAddr);
            bp_set_err(err, errsz, buf);
            return BP_ERR_META;
        }
        appMax = pi->appMax;
    } else {
        /* 与 FirmwarePackage::load() 的白名单一致 */
        if ((h.loadAddr != 0x08020000UL) && (h.loadAddr != 0x0800A000UL)) {
            (void)snprintf(buf, sizeof(buf), "loadAddr=0x%08lX 不是 F407/F103 的 APP 起始地址",
                           (unsigned long)h.loadAddr);
            bp_set_err(err, errsz, buf);
            return BP_ERR_META;
        }
        appMax = 384UL * 1024UL;
    }
    if (h.fwSize > appMax) {
        (void)snprintf(buf, sizeof(buf), "fwSize=%lu 超过 %s 的 APP 区容量 %lu",
                       (unsigned long)h.fwSize,
                       (pi != NULL) ? pi->key : "上限", (unsigned long)appMax);
        bp_set_err(err, errsz, buf);
        return BP_ERR_INPUT;
    }
    if ((h.fwSize == 0U) || ((h.fwSize % BP_FW_ALIGN) != 0U)) {
        bp_set_err(err, errsz, "fwSize 为 0 或未按 8 字节对齐");
        return BP_ERR_CRC;
    }
    return BP_OK;
}
