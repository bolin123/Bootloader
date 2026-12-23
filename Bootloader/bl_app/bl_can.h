/**
 * @file    bl_can.h
 * @brief   CAN 协议层：通道绑定、ID 归属判断、帧编解码与发送封装
 * @note    方案 2.2.3 / 2.5.1~2.5.5。硬件收发由 bl_port.h 契约提供。
 */
#ifndef BL_CAN_H
#define BL_CAN_H

#include "bl_port.h"
#include "bl_image.h"

/** 初始化全部 CAN 通道（仅收 0x09F）并读取内置 Node_ID */
bool bl_can_proto_init(void);

/** WAIT_CMD 窗口内等待 0x09F 上的 0x01 终止启动指令，回填到达通道（I-04） */
blStatus_t bl_can_wait_terminate(uint32_t timeout_ms, blCanCh_t *ch);

/** 绑定活动通道（之后所有帧走该通道） */
bool bl_can_bind_active(blCanCh_t ch);

uint8_t bl_can_node_id(void);

/** ID 是否属于本机：0x09F / PC2DEV(n) / DATA(n)，且方向位合法 */
bool bl_can_is_for_me(const blCanFrame_t *frame);

/** 设备→上位机发帧：ID=BL_ID_DEV2PC(n)，Data[0]=cmd，dlc=1+len */
blStatus_t bl_can_send_cmd(uint8_t cmd, const uint8_t *payload, uint8_t len);

/** 非阻塞取一帧 */
blStatus_t bl_can_recv_cmd(blCanFrame_t *frame);

/** 0x04/0x09/0x0A 的 4 B 会话 Token 校验；无需校验的指令恒返回 true */
bool bl_can_check_token(const blCanFrame_t *frame, uint32_t token);

/** 0x01 的 "@VKEEN" 标识校验 */
bool bl_can_check_magic(const uint8_t *payload);

#endif /* BL_CAN_H */
