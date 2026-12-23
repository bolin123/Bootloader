/**
 * @file    bl_fsm.c
 * @brief   升级状态机：指令分发、块传输(48 B/8 帧/Seq)、超时重传、校验激活
 * @note    方案 2.5.4 / 2.5.6 / 2.5.7 / 2.7。
 *          上位机按 48 B 整块下发，最后一块补 0xFF 至 48 B；
 *          CRC32 只覆盖 [0, fwSize)，故补齐字节不参与校验。
 */
#include <string.h>
#include "bl_fsm.h"
#include "bl_can.h"
#include "bl_image.h"
#include "bl_crc32.h"

typedef struct {
    blFsmState_t state;
    uint32_t token;
    uint32_t tick;         /* 当前事务起点 */
    uint32_t lastFrame;    /* 最近有效帧时刻（会话保活） */
    uint32_t fwSize;
    uint32_t fwCrc32;
    uint32_t loadAddr;
    uint16_t devType;
    uint16_t targetVer;
    uint32_t offset;       /* 已写入暂存区字节数 */
    uint8_t  expectSeq;    /* 0..7 */
    uint8_t  retry;
    uint8_t  infoReady;    /* bit0~3 对应 Sub 1~4 */
    uint8_t  block[BL_BLOCK_SIZE];
} blFsmCtx_t;

static blFsmCtx_t s_ctx;

#if (BL_USE_INDICATOR != 0)
/** 状态机状态 → 指示灯图案（唯一映射点，板级不感知协议状态编码） */
static blIndState_t fsm_ind_state(blFsmState_t st)
{
    switch (st) {
    case BL_ST_WAIT_CMD:
    case BL_ST_CH_SELECT:
    case BL_ST_IDLE:      return BL_IND_BOOT;
    case BL_ST_READY:
    case BL_ST_GET_INFO:  return BL_IND_READY;
    case BL_ST_TRANSFER:  return BL_IND_UPGRADING;
    case BL_ST_VERIFY:    return BL_IND_VERIFY;
    case BL_ST_DONE:      return BL_IND_SUCCESS;
    case BL_ST_ERROR:
    default:              return BL_IND_ERROR;
    }
}
#endif

/* -------------------------------------------------------------------------- */
static void fsm_set_state(blFsmState_t st)
{
    s_ctx.state  = st;
    s_ctx.tick   = bl_sys_ticks();
    s_ctx.retry  = 0U;
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(fsm_ind_state(st));
#endif
}

static blStatus_t fsm_send(uint8_t cmd, const uint8_t *payload, uint8_t len)
{
    blStatus_t r = bl_can_send_cmd(cmd, payload, len);
#if (BL_USE_INDICATOR != 0)
    if (r == BL_OK) {
        bl_sys_indicate(BL_IND_COMM);   /* 发送成功：一次通信脉冲 */
    }
#endif
    return r;
}

static void fsm_send_result(uint8_t result, uint32_t recvSize)
{
    uint8_t p[5];

    p[0] = result;
    bl_put_u32le(&p[1], recvSize);
    (void)fsm_send(BL_CMD_RESULT, p, sizeof(p));
}

static void fsm_abort(void)
{
    s_ctx.token      = 0U;
    s_ctx.offset     = 0U;
    s_ctx.expectSeq  = 0U;
    s_ctx.infoReady  = 0U;
    s_ctx.fwSize     = 0U;
    memset(s_ctx.block, BL_FW_PAD_BYTE, sizeof(s_ctx.block));
    fsm_set_state(BL_ST_IDLE);
}

static void fsm_fail(uint8_t result)
{
    fsm_send_result(result, s_ctx.offset);
    fsm_abort();          /* 内部 fsm_set_state(IDLE) 会把图案复位为 BOOT */
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(BL_IND_ERROR);   /* 覆盖为故障急闪，直到下一次状态迁移 */
#endif
}

/* -------------------------------------------------------------------------- */
static void fsm_send_enum_reply(void)
{
    blImageHead_t h;
    bool has = bl_image_read_active_head(&h);
    uint8_t p[7];

    p[0] = has ? (uint8_t)h.devType : 0U;
    p[1] = has ? h.hwVer : 0U;
    p[2] = has ? h.verMajor : 0U;
    p[3] = has ? h.verMinor : 0U;
    p[4] = has ? h.verBuild : 0U;
    bl_put_u16le(&p[5], has ? (uint16_t)(h.sn & 0xFFFFU) : (uint16_t)bl_can_node_id());
    (void)fsm_send(BL_CMD_ENUM_REPLY, p, sizeof(p));
}

static void fsm_send_info_report(void)
{
    blImageHead_t h;
    bool has = bl_image_read_active_head(&h);
    uint32_t size = has ? h.fwSize : 0U;
    uint32_t crc  = has ? h.fwCrc32 : 0U;
    uint8_t p[7];

    /* 帧 1: DevType(1)+HW(1)+Ver(3)+Size低16(2) */
    memset(p, 0, sizeof(p));
    p[0] = has ? (uint8_t)h.devType : 0U;
    p[1] = has ? h.hwVer : 0U;
    p[2] = has ? h.verMajor : 0U;
    p[3] = has ? h.verMinor : 0U;
    p[4] = has ? h.verBuild : 0U;
    bl_put_u16le(&p[5], (uint16_t)(size & 0xFFFFU));
    (void)fsm_send(BL_CMD_INFO_REPORT, p, 7U);

    /* 连发保护由 bl_can_send() 统一保证：每帧发出后等发送邮箱全部恢复
       空闲再返回，避免 GD32F407 上 TSR.CODE 滞后导致帧2被覆盖/忽略。 */

    /* 帧 2: Size高16(2)+fwCrc32(4) */
    memset(p, 0, sizeof(p));
    bl_put_u16le(&p[0], (uint16_t)(size >> 16U));
    bl_put_u32le(&p[2], crc);
    (void)fsm_send(BL_CMD_INFO_REPORT, p, 6U);
}

/**
 * 广播诊断应答：把 bl_port_diag() 的 30 B 快照拆成 5 帧 0x8E。
 * 请求走 0x09F 广播、应答走 0xA8，不依赖单播 PC2DEV(n) 过滤器，
 * 因此即使单播通路异常也能读到 bank0 的实际内容与固件构建标签。
 */
static void fsm_send_diag(void)
{
    uint8_t blob[BL_PORT_DIAG_LEN];
    uint8_t p[7];
    uint8_t i;

    memset(blob, 0, sizeof(blob));
    bl_port_diag(blob);

    for (i = 0U; i < (BL_PORT_DIAG_LEN / 6U); i++) {
        /* 连发保护由 bl_can_send() 统一保证（等发送邮箱全部空闲后再返回） */
        memset(p, 0, sizeof(p));
        p[0] = i;
        memcpy(&p[1], &blob[(uint32_t)i * 6U], 6U);
        (void)fsm_send(BL_CMD_DIAG_REPORT, p, sizeof(p));
    }
}

static void fsm_send_info_request(uint8_t sub)
{
    uint8_t p = sub;

    (void)fsm_send(BL_CMD_INFO_REQUEST, &p, 1U);
}

static void fsm_send_data_request(void)
{
    uint8_t p[7];

    bl_put_u32le(&p[0], s_ctx.offset);
    bl_put_u16le(&p[4], (uint16_t)BL_BLOCK_SIZE);
    p[6] = s_ctx.expectSeq;   /* 重传时从缺失 Seq 起 */
    (void)fsm_send(BL_CMD_DATA_REQUEST, p, sizeof(p));
}

static void fsm_send_heartbeat(void)
{
    uint8_t p[2];

    p[0] = (uint8_t)s_ctx.state;
    p[1] = (uint8_t)bl_can_get_active();
    (void)fsm_send(BL_CMD_HEARTBEAT_ACK, p, sizeof(p));
}

/* -------------------------------------------------------------------------- */
static void fsm_handle_notify(const blCanFrame_t *f)
{
    blImageHead_t cur;
    bool    has = bl_image_read_active_head(&cur);
    uint8_t devType = f->data[1];
    uint16_t ver    = bl_get_u16le(&f->data[2]);
    uint32_t token  = bl_get_u32le(&f->data[4]);
    uint32_t eraseMs = 0U;

    if ((s_ctx.state != BL_ST_IDLE) && (s_ctx.state != BL_ST_ERROR)) {
        return;
    }
    if (token == 0U) {
        fsm_fail(BL_RES_TOKEN_ERR);
        return;
    }
    /* DevType=0 为通配（无型号信息）：空片首次烧录或通配包时跳过型号比对。
       仅当设备已有有效 APP、且通知携带非零型号且与当前型号不同，才拒绝。 */
    if (has && (devType != 0U) && (devType != (uint8_t)cur.devType)) {
        fsm_fail(BL_RES_MISMATCH);
        return;
    }
    /* v1.5 起支持版本回滚：不再比较 TargetVer 与当前 APP 版本，允许从高版本
       降到低版本；上位机在检测到降版时给出文字提示（不拦截）。
       BL_RES_VER_BACK(0x08) 仅保留协议定义以兼容旧版 Bootloader，本固件不再返回。 */
    /* 只擦暂存区，不动 APP 区（掉电不砖）。
       0x84 的语义是「擦除完成确认」，故必须先擦后答；此处记录真实耗时填入
       EraseMs，便于上位机日志观测 GD32 扇区擦除是否超出心跳宽限期。 */
    {
        uint32_t t0 = bl_sys_ticks();
        if (bl_flash_erase_bank(BL_OTA_START_ADDR) != BL_OK) {
            fsm_fail(BL_RES_ERASE_ERR);
            return;
        }
        eraseMs = bl_sys_ticks() - t0;
        bl_sys_feed_wdg();
    }
    s_ctx.token     = token;
    s_ctx.devType   = (uint16_t)devType;
    s_ctx.targetVer = ver;
    s_ctx.offset    = 0U;
    s_ctx.expectSeq = 0U;
    s_ctx.infoReady = 0U;
    s_ctx.fwSize    = 0U;
    s_ctx.fwCrc32   = 0U;
    s_ctx.loadAddr  = 0U;
    memset(s_ctx.block, BL_FW_PAD_BYTE, sizeof(s_ctx.block));

    /* 0x84 就绪应答 → 进入 GET_INFO 并查询 Sub=1 */
    {
        uint8_t p[3];
        p[0] = BL_RES_OK;
        bl_put_u16le(&p[1], (uint16_t)((eraseMs > 0xFFFFU) ? 0xFFFFU : eraseMs));
        (void)fsm_send(BL_CMD_READY, p, sizeof(p));
    }
    fsm_set_state(BL_ST_GET_INFO);
    fsm_send_info_request(BL_SUB_FW_SIZE);
}

static uint8_t fsm_next_missing_sub(void)
{
    uint8_t sub;

    for (sub = 1U; sub <= BL_SUB_COUNT; sub++) {
        if ((s_ctx.infoReady & (uint8_t)(1U << (sub - 1U))) == 0U) {
            return sub;
        }
    }
    return 0U;
}

static void fsm_handle_info_reply(const blCanFrame_t *f)
{
    uint8_t  sub;
    uint32_t val;

    if (s_ctx.state != BL_ST_GET_INFO) {
        return;
    }
    sub = f->data[1];
    val = bl_get_u32le(&f->data[2]);
    if ((sub < 1U) || (sub > BL_SUB_COUNT)) {
        return;
    }
    switch (sub) {
    case BL_SUB_FW_SIZE:   s_ctx.fwSize   = val; break;
    case BL_SUB_FW_CRC32:  s_ctx.fwCrc32  = val; break;
    case BL_SUB_LOAD_ADDR: s_ctx.loadAddr = val; break;
    case BL_SUB_BLOCK_SIZE:
        if (val != (uint32_t)BL_BLOCK_SIZE) {
            fsm_fail(BL_RES_SIZE_ERR);
            return;
        }
        break;
    default: return;
    }
    s_ctx.infoReady |= (uint8_t)(1U << (sub - 1U));
    s_ctx.tick       = bl_sys_ticks();
    s_ctx.lastFrame  = s_ctx.tick;
    s_ctx.retry      = 0U;

    sub = fsm_next_missing_sub();
    if (sub != 0U) {
        fsm_send_info_request(sub);
        return;
    }
    if ((s_ctx.fwSize == 0U) || (s_ctx.fwSize > BL_APP_MAX_SIZE) ||
        ((s_ctx.fwSize % BL_FW_ALIGN) != 0U)) {
        fsm_fail(BL_RES_NO_SPACE);
        return;
    }
    if (s_ctx.loadAddr != BL_APP_START_ADDR) {
        fsm_fail(BL_RES_MISMATCH);
        return;
    }
    fsm_set_state(BL_ST_TRANSFER);
    fsm_send_data_request();
}

static void fsm_handle_data(const blCanFrame_t *f)
{
    uint8_t  seq;
    uint16_t blockCrc;
    uint8_t  p[3];

    if ((s_ctx.state != BL_ST_TRANSFER) || (f->id != BL_ID_DATA(bl_can_node_id()))) {
        return;
    }
    seq = f->data[1];
    if (seq != s_ctx.expectSeq) {
        /* Seq 不连续/重复：从缺失 Seq 起重发本块 */
        fsm_send_data_request();
        s_ctx.tick = bl_sys_ticks();
        return;
    }
    memcpy(&s_ctx.block[(uint32_t)s_ctx.expectSeq * 6U], &f->data[2], 6U);
    s_ctx.expectSeq++;
    s_ctx.tick      = bl_sys_ticks();
    s_ctx.lastFrame = s_ctx.tick;
    s_ctx.retry     = 0U;

    if (s_ctx.expectSeq < BL_FRAMES_PER_BLOCK) {
        return;
    }
    /* 收齐 8 帧 → 整块 48 B 写入暂存区 → 块确认 */
    if (bl_flash_write(BL_OTA_START_ADDR + s_ctx.offset,
                       s_ctx.block, (uint32_t)BL_BLOCK_SIZE) != BL_OK) {
        fsm_fail(BL_RES_SIZE_ERR);
        return;
    }
    blockCrc = bl_crc16_calc(s_ctx.block, (uint32_t)BL_BLOCK_SIZE);
    p[0] = (uint8_t)BL_SEQ_MAX;
    bl_put_u16le(&p[1], blockCrc);
    (void)fsm_send(BL_CMD_BLOCK_ACK, p, sizeof(p));

    s_ctx.offset    += BL_BLOCK_SIZE;
    s_ctx.expectSeq  = 0U;
    memset(s_ctx.block, BL_FW_PAD_BYTE, sizeof(s_ctx.block));
    if (s_ctx.offset >= s_ctx.fwSize) {
        fsm_set_state(BL_ST_VERIFY);
    } else {
        s_ctx.tick = bl_sys_ticks();
        fsm_send_data_request();
    }
}

/** VERIFY：全量 CRC32 → 构造/写入 APP_INFO → 置 OTA_INFO → 0x88 */
static void fsm_do_verify(void)
{
    uint8_t  buf[BL_BLOCK_SIZE];
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t off, n, recvSize;
    blImageHead_t head;
    blOtaInfo_t   ota;

    /* 1. 从暂存区读回 fwSize 字节做全量 CRC32（校验的是真实写入内容） */
    for (off = 0U; off < s_ctx.fwSize; off += BL_BLOCK_SIZE) {
        n = s_ctx.fwSize - off;
        if (n > BL_BLOCK_SIZE) {
            n = BL_BLOCK_SIZE;
        }
        if (bl_flash_read(BL_OTA_START_ADDR + off, buf, n) != BL_OK) {
            fsm_fail(BL_RES_CRC_ERR);
            return;
        }
        crc = bl_crc32_update(crc, buf, n);
        bl_sys_feed_wdg();
    }
    if (crc != s_ctx.fwCrc32) {
        fsm_fail(BL_RES_CRC_ERR);
        return;
    }

    /* 2. 构造镜像头：nodeId 取 Bootloader 内置值（防串号），其余来自 0x04/0x05 */
    memset(&head, 0, sizeof(head));
    head.magic    = BL_IMAGE_MAGIC;
    head.headSize = (uint16_t)sizeof(head);
    head.fwSize   = s_ctx.fwSize;
    head.fwCrc32  = s_ctx.fwCrc32;
    head.loadAddr = BL_APP_START_ADDR;
    head.devType  = s_ctx.devType;
    head.nodeId   = bl_sys_get_node_id();
    head.verMajor = (uint8_t)(s_ctx.targetVer >> 8U);
    head.verMinor = (uint8_t)(s_ctx.targetVer & 0xFFU);
    head.sn       = (uint32_t)bl_can_node_id();
    head.flags    = BL_IMAGE_FLAG_VALID;
    head.headCrc  = 0U;   /* bl_image_write_head() 内部重算 */

    if (bl_image_write_head(&head) != BL_OK) {
        fsm_fail(BL_RES_APPINFO_ERR);
        return;
    }
    /* 3. 置升级标志；重启后 bl_core_copy_image() 搬运 */
    memset(&ota, 0, sizeof(ota));
    ota.binSize  = s_ctx.fwSize;
    ota.crc32    = s_ctx.fwCrc32;
    ota.binAddress = BL_OTA_START_ADDR;
    if (bl_image_ota_info_write(&ota) != BL_OK) {
        fsm_fail(BL_RES_APPINFO_ERR);
        return;
    }
    recvSize = s_ctx.offset;
    fsm_set_state(BL_ST_DONE);
    fsm_send_result(BL_RES_OK, recvSize);
}

/* -------------------------------------------------------------------------- */
static void fsm_handle_frame(const blCanFrame_t *f)
{
    uint8_t cmd = f->data[0];

    s_ctx.lastFrame = bl_sys_ticks();
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(BL_IND_COMM);   /* 收到有效帧：一次通信脉冲 */
#endif
    switch (cmd) {
    case BL_CMD_ENUM:
        /* 广播避让 (nodeId*2) ms，上限 16 ms */
        bl_sys_delay_ms((uint32_t)bl_can_node_id() * 2U);
        fsm_send_enum_reply();
        break;
    case BL_CMD_DIAG:
        fsm_send_diag();
        break;
    case BL_CMD_INFO_QUERY:
        fsm_send_info_report();
        break;
    case BL_CMD_NOTIFY:
        fsm_handle_notify(f);
        break;
    case BL_CMD_INFO_REPLY:
        fsm_handle_info_reply(f);
        break;
    case BL_CMD_DATA:
        fsm_handle_data(f);
        break;
    case BL_CMD_REBOOT:
        if ((s_ctx.state == BL_ST_DONE) && bl_can_check_token(f, s_ctx.token)) {
            bl_sys_reboot();   /* 不返回 */
        }
        break;
    case BL_CMD_ABORT:
        if (bl_can_check_token(f, s_ctx.token)) {
            fsm_abort();
        }
        break;
    case BL_CMD_HEARTBEAT:
        fsm_send_heartbeat();
        break;
    default:
        break;   /* 未知指令忽略 */
    }
}

/** 状态内定时任务：重传、会话超时、VERIFY 执行、心跳 */
static void fsm_tick(void)
{
    uint32_t now = bl_sys_ticks();
    uint8_t  sub;

    switch (s_ctx.state) {
    case BL_ST_GET_INFO:
        if ((uint32_t)(now - s_ctx.tick) >= BL_T_RESP_MS) {
            if (++s_ctx.retry > BL_MAX_RETRY) {
                fsm_fail(BL_RES_TIMEOUT);
            } else {
                sub = fsm_next_missing_sub();
                if (sub != 0U) {
                    fsm_send_info_request(sub);
                }
                s_ctx.tick = now;
            }
        }
        break;
    case BL_ST_TRANSFER:
        /* 等待 0x07 数据帧超时：重发 0x86（携带 expectSeq，从缺失帧起） */
        if ((uint32_t)(now - s_ctx.tick) >= BL_T_RESP_MS) {
            if (++s_ctx.retry > BL_MAX_RETRY) {
                fsm_fail(BL_RES_TIMEOUT);
            } else {
                fsm_send_data_request();
                s_ctx.tick = now;
            }
        }
        break;
    case BL_ST_VERIFY:
        fsm_do_verify();
        break;
    case BL_ST_DONE:
        if ((uint32_t)(now - s_ctx.tick) >= BL_T_DONE_MS) {
            s_ctx.tick = now;   /* 保持 Bootloader 继续等 0x09 */
        }
        break;
    default:
        break;
    }

    /* 会话保活：30 s 无有效帧则中止回 IDLE */
    if ((s_ctx.state >= BL_ST_GET_INFO) && (s_ctx.state <= BL_ST_DONE)) {
        if ((uint32_t)(now - s_ctx.lastFrame) >= BL_T_SESSION_MS) {
            fsm_fail(BL_RES_TIMEOUT);
        }
    }
}

/* -------------------------------------------------------------------------- */
void bl_fsm_init(void)
{
    memset(&s_ctx, 0, sizeof(s_ctx));
    memset(s_ctx.block, BL_FW_PAD_BYTE, sizeof(s_ctx.block));
    s_ctx.state     = BL_ST_IDLE;
    s_ctx.tick      = bl_sys_ticks();
    s_ctx.lastFrame = s_ctx.tick;
#if (BL_USE_INDICATOR != 0)
    bl_sys_indicate(BL_IND_BOOT);
#endif
}

blFsmState_t bl_fsm_state(void)
{
    return s_ctx.state;
}

void bl_fsm_run(void)
{
    blCanFrame_t f;

    if ((bl_can_recv_cmd(&f) == BL_OK) && bl_can_is_for_me(&f) &&
        bl_can_check_token(&f, s_ctx.token)) {
        fsm_handle_frame(&f);
    }
    fsm_tick();
}

void bl_fsm_loop(void)
{
    for (;;) {
        bl_sys_feed_wdg();
        bl_fsm_run();
    }
}
