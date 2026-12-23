/**
 * @file    bl_fsm.h
 * @brief   升级状态机（方案 2.7）
 */
#ifndef BL_FSM_H
#define BL_FSM_H

#include "bl_port.h"

typedef enum {
    BL_ST_WAIT_CMD = 0,
    BL_ST_CH_SELECT,
    BL_ST_IDLE,
    BL_ST_READY,
    BL_ST_GET_INFO,
    BL_ST_TRANSFER,
    BL_ST_VERIFY,
    BL_ST_DONE,
    BL_ST_ERROR,
    BL_ST_MAX
} blFsmState_t;

/** 初始化为 IDLE（WAIT_CMD/CH_SELECT 由 bl_core 驱动完成后再进入） */
void bl_fsm_init(void);

/** 主循环单次调度：收帧分发 + 状态内定时任务 */
void bl_fsm_run(void);

/** 无限循环：喂狗 + bl_fsm_run()，直到 0x09 触发 bl_sys_reboot() */
void bl_fsm_loop(void);

blFsmState_t bl_fsm_state(void);

#endif /* BL_FSM_H */
