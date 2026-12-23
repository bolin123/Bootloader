/**
 * @file    bl_core.h
 * @brief   启动决策、暂存区搬运、APP 跳转调度（方案 2.4）
 */
#ifndef BL_CORE_H
#define BL_CORE_H

#include "bl_image.h"

/** 启动入口，不返回（跳转 APP / 重启 / 进入 fsm 主循环） */
void bl_core_start(void);

/** 暂存区 → APP 区整包搬运（掉电后 newflag 仍在，可幂等重搬） */
void bl_core_copy_image(const blOtaInfo_t *ota);

/** APP_INFO + 栈顶 + 复位向量全部有效时跳转，否则返回 */
void bl_core_jump(void);

#endif /* BL_CORE_H */
