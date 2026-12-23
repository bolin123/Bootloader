/**
 * @file    bl_can.c
 * @brief   CAN 协议层实现
 * @note    所有多字节字段小端；DLC<2 或 9~15 由 bl_port.c 的中断回调提前丢弃。
 */
#include <string.h>
#include "bl_can.h"

static uint8_t s_nodeId;

bool bl_can_proto_init(void)
{
    s_nodeId = bl_sys_get_node_id();
    if ((s_nodeId < 1U) || (s_nodeId > 8U)) {
        return false;
    }
    return (bl_can_open_all() == BL_OK);
}

uint8_t bl_can_node_id(void)
{
    return s_nodeId;
}

blStatus_t bl_can_wait_terminate(uint32_t timeout_ms, blCanCh_t *ch)
{
    uint32_t start = bl_sys_ticks();
    blCanFrame_t frame;
    blCanCh_t    got;

    if (ch == NULL) {
        return BL_ERR_PARAM;
    }
    for (;;) {
        if (bl_can_poll(&got, &frame) == BL_OK) {
            if ((frame.id == BL_ID_BROADCAST) &&
                (frame.data[0] == BL_CMD_TERMINATE) &&
                bl_can_check_magic(&frame.data[1])) {
                *ch = got;
                return BL_OK;
            }
        }
        if ((uint32_t)(bl_sys_ticks() - start) >= timeout_ms) {
            return BL_ERR_TIMEOUT;
        }
        bl_sys_feed_wdg();
    }
}

bool bl_can_bind_active(blCanCh_t ch)
{
    return (bl_can_bind(ch) == BL_OK);
}

bool bl_can_is_for_me(const blCanFrame_t *frame)
{
    uint8_t cmd;

    if (frame == NULL) {
        return false;
    }
    cmd = frame->data[0];
    if (frame->id == BL_ID_BROADCAST) {
        /* 广播只接受 0x01/0x02/0x0E（且必须是上位机方向）。
           0x0E 为诊断请求：即使单播过滤器异常，也能经广播读到设备快照。 */
        return ((cmd == BL_CMD_TERMINATE) || (cmd == BL_CMD_ENUM) ||
                (cmd == BL_CMD_DIAG)) &&
               !BL_CMD_IS_FROM_DEV(cmd);
    }
    if (frame->id == BL_ID_PC2DEV(s_nodeId)) {
        return !BL_CMD_IS_FROM_DEV(cmd);
    }
    if (frame->id == BL_ID_DATA(s_nodeId)) {
        return (cmd == BL_CMD_DATA);
    }
    return false;
}

blStatus_t bl_can_send_cmd(uint8_t cmd, const uint8_t *payload, uint8_t len)
{
    uint8_t data[8];

    if ((len == 0U) || (len > 7U) || ((payload == NULL) && (len > 0U))) {
        return BL_ERR_PARAM;
    }
    memset(data, 0, sizeof(data));
    data[0] = cmd;
    memcpy(&data[1], payload, len);
    return bl_can_send(BL_ID_DEV2PC(s_nodeId), data, (uint8_t)(1U + len));
}

blStatus_t bl_can_recv_cmd(blCanFrame_t *frame)
{
    return bl_can_recv(frame);
}

bool bl_can_check_token(const blCanFrame_t *frame, uint32_t token)
{
    uint8_t cmd;

    if (frame == NULL) {
        return false;
    }
    cmd = frame->data[0];
    /* 0x09/0x0A 校验已建立的会话 Token；0x04 是会话起点，
       其 Token 由 fsm_handle_notify() 建立并校验非零，不在此比较。 */
    if ((cmd == BL_CMD_REBOOT) || (cmd == BL_CMD_ABORT)) {
        return (bl_get_u32le(&frame->data[1]) == token) && (token != 0U);
    }
    return true;   /* 其余指令不携带 Token */
}

bool bl_can_check_magic(const uint8_t *payload)
{
    static const uint8_t magic[6] = { '@', 'V', 'K', 'E', 'E', 'N' };

    return (payload != NULL) && (memcmp(payload, magic, sizeof(magic)) == 0);
}
