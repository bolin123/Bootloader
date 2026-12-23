/**
 * @file    bl_image.c
 * @brief   镜像头 / OTA_INFO 的 Flash 持久化（A/B 双备份 + 槽位追加写）
 * @note    F407 的 APP_INFO 在 S2(16 KB 单扇区) 内分 A/B 两个 8 KB 槽
 *          (A=0x08008000 / B=0x0800A000，各 227 条)，每槽按 36 B 条目顺序
 *          追加写；仅在槽位写满时才擦 S2 从 0 重写，
 *          擦除前后 newflag 尚未置位，APP 区仍为旧固件，不会变砖（方案 2.2.1 注）。
 */
#include <string.h>
#include <stddef.h>
#include "bl_image.h"
#include "bl_crc32.h"

static bool image_is_blank(const uint8_t *buf, uint32_t len)
{
    uint32_t i;

    for (i = 0U; i < len; i++) {
        if (buf[i] != BL_FW_PAD_BYTE) {
            return false;
        }
    }
    return true;
}

uint16_t bl_image_head_crc(const blImageHead_t *head)
{
    uint8_t tmp[sizeof(blImageHead_t)];
    size_t  off = offsetof(blImageHead_t, headCrc);

    memcpy(tmp, head, sizeof(tmp));
    tmp[off]      = 0U;
    tmp[off + 1U] = 0U;
    return bl_crc16_calc(tmp, (uint32_t)sizeof(tmp));
}

bool bl_image_head_valid(const blImageHead_t *head)
{
    if (head == NULL) {
        return false;
    }
    if ((head->magic != BL_IMAGE_MAGIC) ||
        (head->headSize != (uint16_t)sizeof(blImageHead_t))) {
        return false;
    }
    if (head->headCrc != bl_image_head_crc(head)) {
        return false;
    }
    if (head->nodeId != bl_sys_get_node_id()) {
        return false;
    }
    if (head->loadAddr != BL_APP_START_ADDR) {
        return false;
    }
    if ((head->fwSize == 0U) || (head->fwSize > BL_APP_MAX_SIZE) ||
        ((head->fwSize % BL_FW_ALIGN) != 0U)) {
        return false;
    }
    return ((head->flags & BL_IMAGE_FLAG_VALID) != 0U);
}

/** 取槽内最后一个有效头；遇到全 0xFF 条目即停止（追加写连续） */
static bool image_slot_last_valid(uint32_t base, blImageHead_t *out)
{
    uint32_t i;
    bool found = false;
    uint8_t buf[BL_APP_INFO_ENTRY_SIZE];

    for (i = 0U; i < BL_APP_INFO_ENTRY_MAX; i++) {
        blImageHead_t h;

        if (bl_flash_read(base + (i * BL_APP_INFO_ENTRY_SIZE), buf, sizeof(buf)) != BL_OK) {
            break;
        }
        if (image_is_blank(buf, sizeof(buf))) {
            break;
        }
        memcpy(&h, buf, sizeof(h));
        if (bl_image_head_valid(&h)) {
            *out  = h;
            found = true;
        }
    }
    return found;
}

bool bl_image_read_active_head(blImageHead_t *out)
{
    if (out == NULL) {
        return false;
    }
    /* 写入顺序为「先 B 后 A」，A 槽为最终确认态，优先读 A */
    if (image_slot_last_valid(BL_APP_INFO_SLOT_A_ADDR, out)) {
        return true;
    }
    return image_slot_last_valid(BL_APP_INFO_SLOT_B_ADDR, out);
}

/** 返回槽内首个空白条目索引；写满返回 UINT32_MAX */
static uint32_t image_slot_free_index(uint32_t base)
{
    uint32_t i;
    uint8_t buf[BL_APP_INFO_ENTRY_SIZE];

    for (i = 0U; i < BL_APP_INFO_ENTRY_MAX; i++) {
        if (bl_flash_read(base + (i * BL_APP_INFO_ENTRY_SIZE), buf, sizeof(buf)) != BL_OK) {
            return UINT32_MAX;
        }
        if (image_is_blank(buf, sizeof(buf))) {
            return i;
        }
    }
    return UINT32_MAX;
}

blStatus_t bl_image_write_head(const blImageHead_t *head)
{
    blImageHead_t h;
    uint32_t idxA, idxB;

    if (head == NULL) {
        return BL_ERR_PARAM;
    }
    h = *head;
    h.magic    = BL_IMAGE_MAGIC;
    h.headSize = (uint16_t)sizeof(blImageHead_t);
    h.nodeId   = bl_sys_get_node_id();
    h.loadAddr = BL_APP_START_ADDR;
    h.flags   |= BL_IMAGE_FLAG_VALID;
    h.headCrc  = 0U;
    h.headCrc  = bl_image_head_crc(&h);

    idxA = image_slot_free_index(BL_APP_INFO_SLOT_A_ADDR);
    idxB = image_slot_free_index(BL_APP_INFO_SLOT_B_ADDR);
    if ((idxA == UINT32_MAX) || (idxB == UINT32_MAX)) {
        /* 槽位写满：擦整个信息扇区后从 0 重写（此时 newflag 未置，旧 APP 仍有效） */
        if (bl_flash_erase(BL_APP_INFO_ADDR, BL_APP_INFO_SIZE) != BL_OK) {
            return BL_ERR_FLASH;
        }
        idxA = 0U;
        idxB = 0U;
    }

    /* 先 B 后 A：A 写入成功才代表本次激活生效 */
    if (bl_flash_write(BL_APP_INFO_SLOT_B_ADDR + (idxB * BL_APP_INFO_ENTRY_SIZE),
                       (const uint8_t *)&h, (uint32_t)sizeof(h)) != BL_OK) {
        return BL_ERR_FLASH;
    }
    if (bl_flash_write(BL_APP_INFO_SLOT_A_ADDR + (idxA * BL_APP_INFO_ENTRY_SIZE),
                       (const uint8_t *)&h, (uint32_t)sizeof(h)) != BL_OK) {
        return BL_ERR_FLASH;
    }
    return BL_OK;
}

bool bl_image_ota_info_read(blOtaInfo_t *out)
{
    uint8_t buf[BL_OTA_INFO_ENTRY_SIZE];

    if (out == NULL) {
        return false;
    }
    if (bl_flash_read(BL_OTA_INFO_ADDR, buf, sizeof(buf)) != BL_OK) {
        return false;
    }
    if (image_is_blank(buf, sizeof(buf))) {
        return false;
    }
    memcpy(out, buf, sizeof(*out));
    if ((out->newflag != BL_OTA_FLAG) ||
        (out->binAddress != BL_OTA_START_ADDR) ||
        (out->binSize == 0U) || (out->binSize > BL_APP_MAX_SIZE)) {
        return false;
    }
    /* headCrc 覆盖前 16 B（newflag~crc32） */
    if (out->headCrc != (uint32_t)bl_crc16_calc(buf, 16U)) {
        return false;
    }
    return true;
}

blStatus_t bl_image_ota_info_write(const blOtaInfo_t *info)
{
    uint8_t buf[BL_OTA_INFO_ENTRY_SIZE];

    if (info == NULL) {
        return BL_ERR_PARAM;
    }
    /* OTA_INFO 独占扇区/页，写入前必须整单元擦除 */
    if (bl_flash_erase(BL_OTA_INFO_ADDR, BL_OTA_INFO_ENTRY_SIZE) != BL_OK) {
        return BL_ERR_FLASH;
    }
    memset(buf, 0, sizeof(buf));
    buf[0] = BL_OTA_FLAG;
    bl_put_u32le(&buf[4],  BL_OTA_START_ADDR);
    bl_put_u32le(&buf[8],  info->binSize);
    bl_put_u32le(&buf[12], info->crc32);
    bl_put_u16le(&buf[16], bl_crc16_calc(buf, 16U));
    return bl_flash_write(BL_OTA_INFO_ADDR, buf, (uint32_t)sizeof(buf));
}

blStatus_t bl_image_ota_info_clear(void)
{
    return bl_flash_erase(BL_OTA_INFO_ADDR, BL_OTA_INFO_ENTRY_SIZE);
}
