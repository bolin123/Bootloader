/**
 * @file    bl_core.c
 * @brief   启动决策与搬运/跳转
 * @note    启动顺序（方案 2.4 + R-03/I-03 + I-04）：
 *          上电 → 两路 CAN 只收 0x09F → WAIT_CMD(1s) 内收到 0x01 即绑定通道并驻留；
 *          否则 deinit → 检查 OTA_INFO 搬运 → 检查 APP_INFO 跳转 →
 *          APP 无效则驻留并继续等待人工复位后的 0x01 广播。
 */
#include <string.h>
#include "bl_core.h"
#include "bl_can.h"
#include "bl_fsm.h"
#include "bl_crc32.h"

/** 跳转前是否额外做一次 APP 区全量 CRC32 校验（默认关闭，加快启动） */
#ifndef BL_CORE_VERIFY_APP_CRC
#define BL_CORE_VERIFY_APP_CRC 0
#endif

static void core_can_deinit_all(void)
{
    uint8_t i;

    for (i = 0U; i < bl_can_channel_count(); i++) {
        (void)bl_can_deinit((blCanCh_t)i);
    }
}

static bool core_wait_and_bind(blCanCh_t *ch, uint32_t timeout_ms)
{
    if (bl_can_wait_terminate(timeout_ms, ch) != BL_OK) {
        return false;
    }
    return bl_can_bind_active(*ch);
}

void bl_core_copy_image(const blOtaInfo_t *ota)
{
    uint8_t  buf[BL_BLOCK_SIZE];
    uint32_t off, n, m, gran;

    if ((ota == NULL) || (ota->binSize > BL_APP_MAX_SIZE)) {
        return;
    }
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(BL_IND_COPYING);   /* 重启后的搬运阶段，直至 bl_sys_reboot() */
#endif
    if (bl_flash_erase_bank(BL_APP_START_ADDR) != BL_OK) {
        return;   /* 擦除失败保留 newflag，重启后重试 */
    }
    gran = bl_flash_prog_gran();
    for (off = 0U; off < ota->binSize; off += BL_BLOCK_SIZE) {
        n = ota->binSize - off;
        if (n > BL_BLOCK_SIZE) {
            n = BL_BLOCK_SIZE;
        }
        if (bl_flash_read(ota->binAddress + off, buf, n) != BL_OK) {
            return;
        }
        /* 末块按编程粒度补 0xFF，满足 bl_flash_write 的对齐要求 */
        m = ((n + gran - 1U) / gran) * gran;
        while (n < m) {
            buf[n++] = BL_FW_PAD_BYTE;
        }
        if (bl_flash_write(BL_APP_START_ADDR + off, buf, m) != BL_OK) {
            return;
        }
        bl_sys_feed_wdg();
    }
}

#if (BL_CORE_VERIFY_APP_CRC != 0)
static bool core_app_crc_ok(const blImageHead_t *head)
{
    uint8_t  buf[BL_BLOCK_SIZE];
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t off, n;

    for (off = 0U; off < head->fwSize; off += BL_BLOCK_SIZE) {
        n = head->fwSize - off;
        if (n > BL_BLOCK_SIZE) {
            n = BL_BLOCK_SIZE;
        }
        if (bl_flash_read(BL_APP_START_ADDR + off, buf, n) != BL_OK) {
            return false;
        }
        crc = bl_crc32_update(crc, buf, n);
        bl_sys_feed_wdg();
    }
    return (crc == head->fwCrc32);
}
#endif

void bl_core_jump(void)
{
    blImageHead_t head;
    uint8_t buf[8];
    uint32_t sp, pc;

    if (!bl_image_read_active_head(&head)) {
        return;
    }
    if (bl_flash_read(BL_APP_START_ADDR, buf, sizeof(buf)) != BL_OK) {
        return;
    }
    sp = bl_get_u32le(buf);
    pc = bl_get_u32le(&buf[4]);
    if (!bl_sys_is_valid_sp(sp) || ((pc & 1U) == 0U)) {
        return;
    }
    if (((pc - 1U) < BL_APP_START_ADDR) ||
        ((pc - 1U) >= (BL_APP_START_ADDR + BL_APP_MAX_SIZE))) {
        return;
    }
#if (BL_CORE_VERIFY_APP_CRC != 0)
    if (!core_app_crc_ok(&head)) {
        return;
    }
#endif
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(BL_IND_OFF);   /* 跳转前熄灭，交由 APP 自行接管 PC2 */
#endif
    bl_sys_irq_set(false);
    (void)bl_can_deinit(bl_can_get_active());
    bl_sys_jump_to_app(BL_APP_START_ADDR);   /* 成功则不返回 */
}

void bl_core_start(void)
{
    blCanCh_t   ch = BL_CAN_CH_NONE;
    blOtaInfo_t ota;
    bool        canReady;

    (void)bl_crc_self_test();   /* 自检失败不阻塞启动，调试版可置断言 */

    canReady = bl_can_proto_init();

    /* 1. 启动拦截窗口（上位机持续广播 0x01 覆盖人工复位时刻） */
    if (canReady && core_wait_and_bind(&ch, BL_T_WAIT_CMD_MS)) {
        bl_fsm_init();
#if (BL_USE_INDICATOR != 0)
        bl_sys_indicate(BL_IND_READY);   /* 0x01 拦截成功、通道已绑定 */
#endif
        bl_fsm_loop();          /* 不返回 */
    }
    core_can_deinit_all();

    /* 2. OTA_INFO 搬运：成功后重启再走 3 */
    if (bl_image_ota_info_read(&ota)) {
        bl_core_copy_image(&ota);
        (void)bl_image_ota_info_clear();
        bl_sys_reboot();        /* 不返回 */
    }

    /* 3. 跳转 APP */
    bl_core_jump();

    /* 4. APP 无效：驻留 Bootloader，继续等待人工复位/上电后的 0x01 */
    for (;;) {
        bl_sys_feed_wdg();
        if (canReady && core_wait_and_bind(&ch, BL_T_WAIT_CMD_MS)) {
            bl_fsm_init();
#if (BL_USE_INDICATOR != 0)
            bl_sys_indicate(BL_IND_READY);
#endif
            bl_fsm_loop();
        }
    }
}
