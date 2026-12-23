/**
 * @file    UpgradeController.cpp
 * @brief   上位机协议状态机完整实现（P2~P4）
 * @note    帧格式逐字段对齐 bl_fsm.c / bl_can.c：设备下发帧统一为
 *          [Cmd_ID][payload...]，故设备帧里 payload 的偏移比协议描述多 1。
 *          0x8B 实际为 data[1]=设备状态、data[2]=活动通道号（BL_CAN_CH1=0/CH2=1）。
 */
#include <string.h>
#include <QDateTime>
#include <QStringList>
#include "UpgradeController.h"
#include "Crc32.h"
#include "ProtoDefs.h"

#define ELAPSED(now, start)   ((quint32)((now) - (start)))
#define DUE(now, target)      ((qint32)((now) - (target)) >= 0)

static void put16(quint8 *p, quint16 v)
{ p[0] = (quint8)(v & 0xFFU); p[1] = (quint8)(v >> 8U); }
static void put32(quint8 *p, quint32 v)
{ p[0] = (quint8)v; p[1] = (quint8)(v >> 8U);
  p[2] = (quint8)(v >> 16U); p[3] = (quint8)(v >> 24U); }
static quint16 get16(const quint8 *p)
{ return (quint16)((quint16)p[0] | ((quint16)p[1] << 8U)); }
static quint32 get32(const quint8 *p)
{ return (quint32)p[0] | ((quint32)p[1] << 8U) |
         ((quint32)p[2] << 16U) | ((quint32)p[3] << 24U); }

DeviceRow::DeviceRow()
    : nodeId(0U), devType(0U), hwVer(0U), verMajor(0U), verMinor(0U),
      reserved(0U), snL(0U)
{
}

/* -------------------------------------------------------------------------- */
UpgradeController::UpgradeController(ICanSink *sink, QObject *parent)
    : QObject(parent), m_sink(sink), m_state(S0_Disconnected), m_phase(PH_NONE),
      m_now(0U), m_pkgOk(false), m_token(0U), m_nodeId(0U),
      m_channelHandle(0U),
      m_reportFrame1(false), m_reportFrame2(false), m_infoReportSeen(false),
      m_diagMask(0U), m_diagWait(false), m_diagReqMs(0U),
      m_reportDevType(0U), m_reportHw(0U),
      m_reportVerMaj(0U), m_reportVerMin(0U), m_reportReserved(0U),
      m_reportSizeHi(0U), m_reportSizeLo(0U), m_reportCrc(0U),
      m_handshakeStart(0U), m_nextBroadcastMs(0U), m_nextEnumMs(0U),
      m_enumWindowEnd(0U), m_enumSeenMask(0U),
      m_enumProbeEnd(0U), m_enumRoundHadReply(false),
      m_enumConflictId(0U), m_enumDupSameCnt(0U),
      m_nextHeartbeatMs(0U), m_nextTxMs(0U),
      m_lastUiMs(0U), m_lastFrameMs(0U), m_lastProgressMs(0U),
      m_sessionStartMs(0U), m_broadcastOn(false),
      m_fwSize(0U), m_fwCrc32(0U), m_offset(0U), m_startSeq(0U),
      m_blockCrc(0U), m_doneBlocks(0), m_totalBlocks(0), m_retries(0),
      m_hbMiss(0), m_hbMissLimit(BL_HB_MISS_LIMIT), m_hbCount(0), m_framesSent(0),
      m_bytesInWindow(0U), m_windowStartMs(0U), m_rateKBs(0.0),
      m_pendingLogFrom(-1), m_pendingLogTo(-1),
      m_lastResult(0xFFU), m_abortSent(false), m_hadReq(false), m_lastOffset(0U)
{
    memset(m_diag, 0, sizeof(m_diag));
}

UpgradeController::State UpgradeController::state() const { return m_state; }
UpgradeController::Phase UpgradeController::phase() const { return m_phase; }
void UpgradeController::setClock(quint32 now) { m_now = now; }

/* ========================================================================== */
/* 发帧                                                                        */
/* ========================================================================== */
void UpgradeController::send(quint32 id, const quint8 *data, quint8 dlc)
{
    if (m_sink != 0) {
        m_sink->sinkSendFrame(id, data, dlc);
    }
}

void UpgradeController::sendCmd(quint8 cmd, const quint8 *payload, quint8 len)
{
    quint8 d[8];
    if ((len > 7U) || (m_nodeId == 0U)) {
        return;
    }
    memset(d, 0, sizeof(d));
    d[0] = cmd;
    if ((len > 0U) && (payload != 0)) {
        memcpy(&d[1], payload, len);
    }
    send(BL_ID_PC2DEV(m_nodeId), d, (quint8)(1U + len));
}

void UpgradeController::sendBroadcast(quint8 cmd, const quint8 *payload, quint8 len)
{
    quint8 d[8];
    if (len > 7U) {
        return;
    }
    memset(d, 0, sizeof(d));
    d[0] = cmd;
    if ((len > 0U) && (payload != 0)) {
        memcpy(&d[1], payload, len);
    }
    send(BL_ID_BROADCAST, d, (quint8)(1U + len));
}

void UpgradeController::sendTerminate()
{
    quint8 p[7];
    memcpy(p, BL_MAGIC_STR, BL_MAGIC_LEN);
    p[6] = (quint8)(m_token & 0xFFU);
    sendBroadcast(BL_CMD_TERMINATE, p, sizeof(p));       /* DLC=8 */
}

void UpgradeController::sendEnum()
{
    quint8 p = (quint8)(m_token & 0xFFU);
    sendBroadcast(BL_CMD_ENUM, &p, 1U);                   /* DLC=2 */
    /* 只开一轮收集窗口，不清空 m_devices、不 publish：
       多设备的 0x82 按 (nodeId*2) ms 避让错峰到达，必须让它们在同一窗口
       内累积完，窗口到期再一次性重建 UI；否则每收一帧重建一次表格，
       现场表现就是「列表来回跳、始终只看到一台」。
       窗口由「首份 0x82 到达」触发，而不是由 0x02 发出触发：
       人工复位时机不确定，设备可能在上一次探测之后很久才上线。 */
    m_enumWindowEnd  = 0U;
    m_enumSeenMask   = 0U;
    m_enumRoundHadReply = false;
    m_enumConflictId = 0U;
    m_enumDupSameCnt = 0U;
    m_enumProbeEnd = m_now + (2U * BL_T_ENUM_MS);
}

void UpgradeController::sendInfoQuery()
{
    quint8 p = 0U;
    sendCmd(BL_CMD_INFO_QUERY, &p, 1U);                   /* DLC=2 */
}

void UpgradeController::sendNotify()
{
    quint8 p[7];
    quint16 targetVer = (quint16)(((quint16)m_info.verMajor << 8U) |
                                  (quint16)m_info.verMinor);
    p[0] = (quint8)m_info.devType;
    put16(&p[1], targetVer);                             /* [1]=minor [2]=major */
    put32(&p[3], m_token);
    sendCmd(BL_CMD_NOTIFY, p, sizeof(p));                 /* DLC=8 */
}

void UpgradeController::sendInfoReply(quint8 sub)
{
    quint8 p[5];
    quint32 val;
    switch (sub) {
    case BL_SUB_FW_SIZE:    val = m_fwSize;              break;
    case BL_SUB_FW_CRC32:   val = m_fwCrc32;             break;
    case BL_SUB_LOAD_ADDR:  val = m_info.loadAddr;       break;
    case BL_SUB_BLOCK_SIZE: val = BL_BLOCK_SIZE;         break;
    default: return;
    }
    p[0] = sub;
    put32(&p[1], val);
    sendCmd(BL_CMD_INFO_REPLY, p, sizeof(p));              /* DLC=6 */
}

void UpgradeController::sendHeartbeat()
{
    quint8 p = 0U;    /* 上位机 State 填 0 */
    sendCmd(BL_CMD_HEARTBEAT, &p, 1U);                    /* DLC=2 */
}

void UpgradeController::sendReboot()
{
    quint8 p[4];
    put32(p, m_token);
    sendCmd(BL_CMD_REBOOT, p, sizeof(p));                  /* DLC=5 */
    csv(1, "TX", BL_ID_PC2DEV(m_nodeId), "0x09", m_lastOffset, -1, 0, m_retries,
        QString("确认重启 Token=0x%1").arg(m_token, 8, 16, QChar('0')));
}

void UpgradeController::sendAbort()
{
    quint8 p[4];
    put32(p, m_token);
    sendCmd(BL_CMD_ABORT, p, sizeof(p));                   /* DLC=5 */
    csv(2, "TX", BL_ID_PC2DEV(m_nodeId), "0x0A", m_lastOffset, -1, 0, m_retries,
        QString("中止升级 Token=0x%1").arg(m_token, 8, 16, QChar('0')));
}

/** 装填 0x07 帧队列：从 startSeq 到 7，每帧 Seq(1)+6 B 数据 */
void UpgradeController::enqueueDataFrames(quint32 offset, quint8 startSeq)
{
    const QByteArray &fw = m_pkg.firmware();
    quint8  block[BL_BLOCK_SIZE];
    quint8  seq, i;
    quint32 src;

    /* 本地构造完整 48 B（越界补 0xFF），用于与 0x87.BlockCrc16 比对 */
    for (i = 0U; i < BL_BLOCK_SIZE; i++) {
        src = offset + (quint32)i;
        block[i] = (src < m_fwSize) ? (quint8)fw.at((int)src) : (quint8)BL_FW_PAD_BYTE;
    }
    m_blockCrc = crc16Calc(block, BL_BLOCK_SIZE);

    m_txQueue.clear();
    for (seq = startSeq; seq <= BL_SEQ_MAX; seq++) {
        TxFrame f;
        memset(&f, 0, sizeof(f));
        f.id  = BL_ID_DATA(m_nodeId);
        f.dlc = 8U;
        f.data[0] = BL_CMD_DATA;
        f.data[1] = seq;
        for (i = 0U; i < 6U; i++) {
            /* 与设备 bl_fsm.c 一致：block[seq*6 + i] */
            f.data[2U + i] = block[(quint32)seq * 6U + i];
        }
        m_txQueue.append(f);
    }
    m_offset    = offset;
    m_startSeq  = startSeq;
    m_lastOffset = offset;
    m_nextTxMs  = m_now;
    emitDetail(offset, startSeq, m_blockCrc);
}

/** 每 2 ms 发一帧，避免一次塞满驱动队列，也贴合 T_FRAME 约束 */
void UpgradeController::flushTxQueue(quint32 now)
{
    if (m_txQueue.isEmpty()) {
        return;
    }
    if (ELAPSED(now, m_nextTxMs) < 2U) {
        return;
    }
    TxFrame f = m_txQueue.takeFirst();
    send(f.id, f.data, f.dlc);
    m_nextTxMs     = now;
    m_framesSent++;
    m_bytesInWindow += 6U;
}

/* ========================================================================== */
/* 状态与会话                                                                  */
/* ========================================================================== */
quint32 UpgradeController::newToken()
{
    static quint32 s = 0xA5A5A5A5U;
    quint32 t = (quint32)QDateTime::currentMSecsSinceEpoch() ^
               (quint32)(quintptr)this ^ (s += 0x9E3779B9U);
    return (t == 0U) ? 0x5A5A1234U : t;
}

void UpgradeController::setState(State st, const QString &hint)
{
    if (m_state != st) {
        m_state = st;
        emit stateChanged((int)st, hint);
    }
}

void UpgradeController::setPhase(Phase ph)
{
    m_phase = ph;
}

void UpgradeController::resetSession(bool keepPackage)
{
    m_token          = newToken();
    m_nodeId         = 0U;
    m_devices.clear();
    m_reportFrame1  = false;
    m_reportFrame2  = false;
    m_infoReportSeen = false;
    m_diagMask       = 0U;
    m_diagWait       = false;
    memset(m_diag, 0, sizeof(m_diag));
    m_fwSize         = keepPackage ? m_info.fwSize  : 0U;
    m_fwCrc32        = keepPackage ? m_info.fwCrc32 : 0U;
    m_offset         = 0U;
    m_startSeq      = 0U;
    m_blockCrc      = 0U;
    m_doneBlocks    = 0;
    m_totalBlocks   = keepPackage ? BL_BLOCK_COUNT(m_info.fwSize) : 0;
    m_retries       = 0;
    m_hbMiss        = 0;
    m_hbMissLimit   = BL_HB_MISS_LIMIT;
    m_hbCount       = 0;
    m_framesSent    = 0;
    m_bytesInWindow = 0U;
    m_rateKBs       = 0.0;
    m_txQueue.clear();
    m_pendingLogFrom = -1;
    m_pendingLogTo   = -1;
    m_lastResult     = 0xFFU;
    m_abortSent      = false;
    m_hadReq          = false;
    m_lastOffset     = 0U;
    m_broadcastOn   = false;
    m_nextHeartbeatMs = 0U;
    m_enumWindowEnd  = 0U;
    m_enumSeenMask   = 0U;
    m_enumProbeEnd   = 0U;
    m_enumRoundHadReply = false;
    m_enumConflictId = 0U;
    m_enumDupSameCnt = 0U;
    m_phase          = PH_NONE;
    /* m_devices 已清空，必须同步通知 UI，否则旧行会一直留在「在线设备列表」 */
    publishDevices();
    emit sessionInfo(m_token, m_nodeId, m_channelLabel);
}

void UpgradeController::setChannel(quint32 handle, const QString &label)
{
    m_channelHandle = handle;
    m_channelLabel  = label;
    emit sessionInfo(m_token, m_nodeId, m_channelLabel);
}

void UpgradeController::beginHandshake()
{
    resetSession(true);
    m_handshakeStart  = m_now;
    m_nextBroadcastMs = m_now;
    m_nextEnumMs      = m_now;
    m_lastFrameMs     = m_now;
    m_lastUiMs        = m_now;
    m_windowStartMs   = m_now;
    m_sessionStartMs  = m_now;
    m_broadcastOn    = true;
    setState(S1_Handshake, QString("请手动复位 / 重新上电目标设备"));
    sendTerminate();
    sendEnum();
    log(0, QString("进入握手，Token=0x%1，通道 %2，%3 s 内请手动复位/上电")
               .arg(m_token, 8, 16, QChar('0')).arg(m_channelLabel)
               .arg(BL_T_HANDSHAKE_MS / 1000U));
    csv(0, "TX", BL_ID_BROADCAST, "0x01", 0U, -1, 0, 0,
        QString("开始 20ms 持续广播 magic=%1").arg(QString(BL_MAGIC_STR)));
}

void UpgradeController::rehandshake()
{
    log(0, QString("重新握手（新 Token）"));
    beginHandshake();
}

void UpgradeController::refreshEnum()
{
    if ((m_state != S2_Ready) && (m_state != SE_Error)) {
        return;
    }
    m_devices.clear();
    publishDevices();      /* 先清空，本轮 0x82 到达后再重建；掉电则保持空 */
    sendEnum();
    log(0, QString("重新枚举 0x02（%1 ms 收集窗口）：已清空在线列表，等待本轮 0x82")
               .arg(BL_T_ENUM_MS));
}

void UpgradeController::selectNode(quint8 nodeId)
{
    if ((nodeId < BL_NODE_ID_MIN) || (nodeId > BL_NODE_ID_MAX)) {
        return;
    }
    m_nodeId = nodeId;
    m_reportFrame1 = false;
    m_reportFrame2 = false;
    m_infoReportSeen = false;
    emit sessionInfo(m_token, m_nodeId, m_channelLabel);
    log(0, QString("选中设备 nodeId=%1，三个 ID：PC2DEV=0x%2 DEV2PC=0x%3 DATA=0x%4")
               .arg((int)nodeId)
               .arg(BL_ID_PC2DEV(nodeId), 3, 16, QChar('0'))
               .arg(BL_ID_DEV2PC(nodeId), 3, 16, QChar('0'))
               .arg(BL_ID_DATA(nodeId), 3, 16, QChar('0')));
    sendInfoQuery();
    csv(0, "TX", BL_ID_PC2DEV(nodeId), "0x03", 0U, -1, 0, 0,
        QString("查询当前 APP 版本"));
}

/**
 * 手动查询当前 APP 版本（0x03）—— 排障用的「单播通路判据」。
 * 选中设备时 selectNode() 已自动发过一次 0x03，但重复点同一行会被
 * onDeviceSelected() 的同步判定早退；这里提供可重复触发的显式入口，
 * 且不涉及擦除，是判断 PC2DEV(node) 是否被硬件过滤器放行的干净手段。
 */
void UpgradeController::queryInfo()
{
    if (m_nodeId == 0U) {
        log(2, QString("查询失败：尚未选中设备，请在「在线设备」表里点选一行"));
        return;
    }
    if (m_state != S2_Ready) {
        log(2, QString("查询失败：仅就绪态（S2）可查询当前 APP 版本"));
        return;
    }
    m_reportFrame1   = false;
    m_reportFrame2   = false;
    m_infoReportSeen = false;
    sendInfoQuery();
    log(0, QString("手动查询当前 APP 版本：已发 0x03 @0x%1（nodeId=%2），"
                   "等待 0x83 两帧")
               .arg(BL_ID_PC2DEV(m_nodeId), 3, 16, QChar('0'))
               .arg((int)m_nodeId));
    csv(0, "TX", BL_ID_PC2DEV(m_nodeId), "0x03", 0U, -1, 0, 0,
        QString("手动查询当前 APP 版本（单播通路判据）"));
}

/**
 * 广播诊断：0x0E @0x09F → 5 帧 0x8E @DEV2PC(n)。
 * 请求走广播、不依赖 PC2DEV(n) 单播过滤器，因此在单播全丢时仍能
 * 读到设备里的固件构建标签与 bank0 过滤器实际内容，用于判定
 * 「新固件是否已烧进设备」和「过滤器是否只放了广播」。
 */
void UpgradeController::sendDiagnostic()
{
    quint8 p = 0U;

    m_diagMask  = 0U;
    m_diagWait  = true;
    m_diagReqMs = m_now;
    memset(m_diag, 0, sizeof(m_diag));
    sendBroadcast(BL_CMD_DIAG, &p, 1U);       /* DLC=2 */
    log(0, QString("设备诊断：已发 0x0E @0x09F，等待 0x8E 五帧快照"));
    csv(0, "TX", BL_ID_BROADCAST, "0x0E", 0U, -1, 0, 0,
        QString("请求设备诊断快照（构建标签 + bank0 过滤器）"));
}

void UpgradeController::handleDiagReport(const quint8 *d, quint8 dlc)
{
    quint8   sub;
    quint32  tag, abi, fa1r, fm1r, fs1r, fr1, fr2, pc2dev;
    quint16  fmr;
    quint32  ids[4];
    bool     bankOk, idOk;
    int      i;
    quint8   node;

    if (dlc < 8U) {
        return;
    }
    sub = d[1];
    if (sub >= 5U) {
        return;
    }
    if (m_diagMask == 0U) {
        log(0, QString("设备诊断：已收到 0x8E 首帧（Sub=%1）").arg((int)sub));
    }
    memcpy(&m_diag[(int)sub * 6], &d[2], 6U);
    m_diagMask = (quint8)(m_diagMask | (quint8)(1U << sub));
    if (m_diagMask != 0x1FU) {
        return;   /* 等 5 帧收齐再一次性解析 */
    }
    m_diagWait = false;

    tag  = get32(&m_diag[0]);
    abi  = (quint32)get16(&m_diag[4]);
    node = m_diag[6];
    fa1r = get32(&m_diag[8]);
    fm1r = get32(&m_diag[12]);
    fs1r = get32(&m_diag[16]);
    fr1  = get32(&m_diag[20]);
    fr2  = get32(&m_diag[24]);
    fmr  = get16(&m_diag[28]);

    csv(0, "RX", 0xA8U, "0x8E", 0U, -1, 0, 0,
        QString("设备诊断快照 5 帧齐全"));
    log(0, QString("设备诊断：BuildTag=0x%1 ABI=0x%2 nodeId=%3 活动通道=%4")
               .arg(tag, 8, 16, QChar('0')).arg(abi, 4, 16, QChar('0'))
               .arg((int)node)
               .arg(m_diag[7] == 0xFFU ? QString("未绑定") : QString::number((int)m_diag[7])));
    log(0, QString("设备诊断：FA1R=0x%1 FM1R=0x%2 FS1R=0x%3 FMR=0x%4")
               .arg(fa1r, 8, 16, QChar('0')).arg(fm1r, 8, 16, QChar('0'))
               .arg(fs1r, 8, 16, QChar('0')).arg((uint)fmr, 4, 16, QChar('0')));
    log(0, QString("设备诊断：bank0 FR1=0x%1 FR2=0x%2")
               .arg(fr1, 8, 16, QChar('0')).arg(fr2, 8, 16, QChar('0')));

    ids[0] = (fr1 & 0xFFFFU) >> 5U;
    ids[1] = (fr1 >> 16U) >> 5U;
    ids[2] = (fr2 & 0xFFFFU) >> 5U;
    ids[3] = (fr2 >> 16U) >> 5U;
    pc2dev = BL_ID_PC2DEV(m_nodeId != 0U ? (quint32)m_nodeId : (quint32)node);
    bankOk = ((fa1r & 1U) != 0U) && ((fm1r & 1U) != 0U) && ((fs1r & 1U) == 0U);
    idOk   = false;
    for (i = 0; i < 4; i++) {
        if (ids[i] == pc2dev) { idOk = true; }
    }
    log(0, QString("设备诊断：bank0 四槽 ID = 0x%1 / 0x%2 / 0x%3 / 0x%4；"
                  "期望含 PC2DEV(n)=0x%5")
               .arg(ids[0], 3, 16, QChar('0')).arg(ids[1], 3, 16, QChar('0'))
               .arg(ids[2], 3, 16, QChar('0')).arg(ids[3], 3, 16, QChar('0'))
               .arg(pc2dev, 3, 16, QChar('0')));

    if (tag < BL_BUILD_TAG_MIN) {
        log(2, QString("设备诊断：BuildTag=0x%1 低于当前版本 0x%2 —— "
                      "设备里跑的是旧 BOOT，请先重烧 MDK-ARM/Out 下的最新 .bin！")
                   .arg(tag, 8, 16, QChar('0'))
                   .arg((uint)BL_BUILD_TAG_MIN, 4, 16, QChar('0')));
    } else {
        log(0, QString("设备诊断：固件构建标签 >= 0x%1，为最新版本")
                   .arg((uint)BL_BUILD_TAG_MIN, 4, 16, QChar('0')));
    }
    if (!bankOk) {
        log(2, QString("设备诊断：bank0 未处于「16-bit IDLIST 且已激活」"
                      "（FA1R/FM1R bit0 应为 1、FS1R bit0 应为 0）"));
    }
    if (!idOk) {
        log(2, QString("设备诊断：bank0 未包含 PC2DEV(n)=0x%1 —— "
                      "单播帧必被硬件过滤丢弃（0x03/0x04 无应答的根因）")
                   .arg(pc2dev, 3, 16, QChar('0')));
    } else if (bankOk) {
        log(0, QString("设备诊断：单播过滤器已放行 0x%1，可点「查询 APP 版本」验证")
                   .arg(pc2dev, 3, 16, QChar('0')));
    }
}

bool UpgradeController::loadPackage(const QString &path, QString *err)
{
    if (!m_pkg.load(path, &m_info)) {
        m_pkgOk = false;
        if (err != 0) { *err = m_info.error; }
        log(2, QString("固件包加载失败：") + m_info.error);
        return false;
    }
    m_pkgOk  = true;
    m_pkgPath = path;
    m_fwSize  = m_info.fwSize;
    m_fwCrc32 = m_info.fwCrc32;
    m_totalBlocks = BL_BLOCK_COUNT(m_info.fwSize);
    QString kv = QString("nodeId=%1;devType=0x%2;ver=%3;fwSize=%4;crc32=0x%5;loadAddr=0x%6;path=%7")
                    .arg((int)m_info.nodeId)
                    .arg(m_info.devType, 4, 16, QChar('0'))
                    .arg(m_info.version)
                    .arg(m_info.fwSize)
                    .arg(m_info.fwCrc32, 8, 16, QChar('0'))
                    .arg(m_info.loadAddr, 8, 16, QChar('0'))
                    .arg(path);
    emit packageInfo(kv);
    emit progress(0, m_totalBlocks, 0.0, 0, 0);
    log(0, QString("固件包已加载：%1，%2 字节，%3 块，CRC32=0x%4")
               .arg(path).arg(m_info.fwSize).arg(m_totalBlocks)
               .arg(m_info.fwCrc32, 8, 16, QChar('0')));
    csv(0, "SYS", 0U, "PKG", 0U, -1, 0, 0, QString("加载固件包 %1").arg(path));
    return true;
}

void UpgradeController::startUpgrade()
{
    DeviceRow row;
    bool found = false;
    int i;
    if (m_state != S2_Ready) {
        return;
    }
    if (m_enumConflictId != 0U) {
        log(2, QString("无法开始：nodeId=%1 存在 ID 冲突（同一轮 0x02 收到两份内容"
                       "不同的 0x82）。请只保留一台设备在线、其余掉电，然后点「刷新设备」")
                   .arg((int)m_enumConflictId));
        return;
    }
    if (!m_pkgOk) {
        log(2, QString("无法开始：尚未加载合法固件包"));
        return;
    }
    if (m_nodeId == 0U) {
        log(2, QString("无法开始：会话内未选中在线设备（请在设备列表点选 nodeId 行；"
                       "重新握手后需重新确认选中）"));
        return;
    }
    for (i = 0; i < m_devices.size(); i++) {
        if (m_devices.at(i).nodeId == m_nodeId) {
            row = m_devices.at(i);
            found = true;
            break;
        }
    }
    if (!found) {
        log(2, QString("无法开始：所选设备不在枚举列表中"));
        return;
    }
    if (m_info.nodeId != m_nodeId) {
        if (m_nodeId == BL_NODE_ID_DEFAULT) {
            /* 救砖模式：固件在 Node_ID 保留区被抹掉时回落默认值，
               此时允许包内 nodeId 不同，保证「免注入也能升级」。
               前提是现场只保留一台设备在线（用户手动给其余设备掉电）。 */
            log(1, QString("[救砖模式] 设备 nodeId=%1 为默认值（保留区未烧写/被抹除），"
                           "忽略一机一包 nodeId 校验（包内=%2）；"
                           "请确保总线上仅此一台设备在线")
                       .arg((int)m_nodeId).arg((int)m_info.nodeId));
        } else {
            log(2, QString("一机一包校验失败：包内 nodeId=%1，所选设备 nodeId=%2")
                       .arg((int)m_info.nodeId).arg((int)m_nodeId));
            return;
        }
    }
    /* DevType=0 = 未知/未编程：协议规定无有效 APP 时 0x82/0x83 全 0x00，
       亦允许打包工具产出 0 号通配包。任一侧为 0 表示无型号信息可比，
       跳过型号比对；其余情况仍严格执行一机一包型号校验。 */
    if ((row.devType != 0U) && (m_info.devType != 0U) &&
        (row.devType != m_info.devType)) {
        log(2, QString("一机一包校验失败：包内 DevType=0x%1，设备 DevType=0x%2")
                   .arg(m_info.devType, 4, 16, QChar('0'))
                   .arg(row.devType, 4, 16, QChar('0')));
        return;
    }
    if (row.devType == 0U) {
        log(1, QString("设备 DevType=0x0000（空片，无有效 APP），跳过型号比对；"
                       "本次升级将写入包内 DevType=0x%1")
                   .arg(m_info.devType, 4, 16, QChar('0')));
    } else if (m_info.devType == 0U) {
        log(1, QString("包内 DevType=0x0000（通配包），跳过型号比对；"
                       "设备当前型号 0x%1 将被覆盖为 0")
                   .arg(row.devType, 4, 16, QChar('0')));
    }
    if ((m_info.loadAddr != BL_APP_START_F407) &&
        (m_info.loadAddr != BL_APP_START_F103)) {
        log(2, QString("一机一包校验失败：loadAddr=0x%1 不属于 F407/F103 APP 区")
                   .arg(m_info.loadAddr, 8, 16, QChar('0')));
        return;
    }
    if (m_info.fwSize > BL_APP_MAX_F407) {
        log(2, QString("一机一包校验失败：fwSize 超过最大 APP 区容量"));
        return;
    }

    /* v1.5 版本回滚：固件已放开 BL_RES_VER_BACK 拦截，这里只给文字提示。
       设备 DevType=0 表示空片/无有效 APP，此时「当前版本」无意义，不提示。 */
    if (row.devType != 0U) {
        quint32 targetVer = ((quint32)m_info.verMajor << 8U) | (quint32)m_info.verMinor;
        quint32 curVer    = ((quint32)row.verMajor << 8U) | (quint32)row.verMinor;
        if (targetVer < curVer) {
            log(1, QString("[版本回滚] 设备当前 %1.%2 → 目标 %3，本次为降版升级，"
                           "BOOT 允许继续；完成后 APP_INFO 将记录为低版本")
                       .arg((int)row.verMajor).arg((int)row.verMinor)
                       .arg(m_info.version));
        }
    }

    if (!m_infoReportSeen) {
        /* 0x03 是纯查询、不涉及擦除。选中后从未收到 0x83 就说明
           PC2DEV(node) 单播通路没建立（典型：绑定后过滤器扰乱），
           此时发 0x04 只会空等 12 s 心跳并被误判成「设备变砖」。 */
        log(1, QString("[单播预警] 选中 nodeId=%1 后尚未收到 0x83 信息报告，"
                       "0x%2 单播通路可能未建立；若本次无 0x84，"
                       "请先点「查询 APP 版本」按钮验证，并检查绑定后过滤器")
                   .arg((int)m_nodeId)
                   .arg(BL_ID_PC2DEV(m_nodeId), 3, 16, QChar('0')));
    }

    m_fwSize          = m_info.fwSize;
    m_fwCrc32         = m_info.fwCrc32;
    m_totalBlocks    = BL_BLOCK_COUNT(m_fwSize);
    m_doneBlocks     = 0;
    m_offset         = 0U;
    m_retries        = 0;
    m_hbMiss         = 0;
    m_hbMissLimit    = BL_HB_MISS_LIMIT_ERASE;   /* 等 0x84 期间设备正在擦 Flash */
    m_hbCount        = 0;
    m_framesSent     = 0;
    m_bytesInWindow  = 0U;
    m_rateKBs        = 0.0;
    m_pendingLogFrom = -1;
    m_pendingLogTo   = -1;
    m_lastResult     = 0xFFU;
    m_abortSent      = false;
    m_hadReq          = false;
    m_txQueue.clear();
    m_sessionStartMs = m_now;
    m_lastFrameMs    = m_now;
    m_lastProgressMs = m_now;
    m_windowStartMs  = m_now;
    m_nextHeartbeatMs = m_now + BL_T_HEARTBEAT_MS;
    m_broadcastOn    = false;
    setState(S3_Transfer, QString("正在升级，请勿断电"));
    setPhase(PH_WAIT_READY);
    sendNotify();
    emit progress(0, m_totalBlocks, 0.0, 0, 0);
    log(0, QString("发送 0x04 升级通知：DevType=0x%1 TargetVer=%2 Token=0x%3")
               .arg(m_info.devType, 4, 16, QChar('0')).arg(m_info.version)
               .arg(m_token, 8, 16, QChar('0')));
    log(0, QString("等待 0x84：设备正在擦除 OTA 暂存区（3×128 KB 扇区），"
                   "心跳掉线判据临时放宽到 %1 s，收到 0x84 后恢复 %2 s")
               .arg(BL_HB_MISS_LIMIT_ERASE).arg(BL_HB_MISS_LIMIT));
    csv(0, "TX", BL_ID_PC2DEV(m_nodeId), "0x04", 0U, -1, 0, 0,
        QString("升级通知 DevType=0x%1 Ver=%2")
            .arg(m_info.devType, 4, 16, QChar('0')).arg(m_info.version));
}

void UpgradeController::abortUpgrade()
{
    if (m_nodeId != 0U) {
        sendAbort();
    }
    m_abortSent = true;
    fail(QString("已中止升级，设备回到 IDLE，可重新升级"));
}

void UpgradeController::confirmReboot()
{
    if (m_state != S4_Confirm) {
        return;
    }
    sendReboot();
    finish(QString("设备正在搬运并启动新 APP，约数秒，请勿断电"));
}

void UpgradeController::connectionLost()
{
    /* CAN 断开即视为所有设备离线，列表必须同步清空 */
    m_devices.clear();
    publishDevices();
    if ((m_state == S3_Transfer) || (m_state == S4_Confirm)) {
        fail(QString("CAN 连接断开，最后块偏移 0x%1；重连后需从头升级")
                 .arg(m_lastOffset, 8, 16, QChar('0')));
    } else {
        setState(S0_Disconnected, QString("已断开"));
        m_broadcastOn = false;
    }
}

void UpgradeController::fail(const QString &text, quint8 code)
{
    m_lastResult = code;
    log(2, text);
    if ((m_state == S3_Transfer) && !m_abortSent && (m_nodeId != 0U) && (code == 0xFFU)) {
        sendAbort();
    }
    m_broadcastOn    = false;
    m_nextHeartbeatMs = 0U;
    m_txQueue.clear();
    setState(SE_Error, text);
    emit sessionSummary(QString("结果=失败;提示=%1;nodeId=%2;Token=0x%3;已传块=%4;总块=%5;"
                                 "重传=%6;耗时=%7s;最后偏移=0x%8;结果码=0x%9")
                            .arg(text).arg((int)m_nodeId)
                            .arg(m_token, 8, 16, QChar('0'))
                            .arg(m_doneBlocks).arg(m_totalBlocks).arg(m_retries)
                            .arg(ELAPSED(m_now, m_sessionStartMs) / 1000U)
                            .arg(m_lastOffset, 8, 16, QChar('0'))
                            .arg(code, 2, 16, QChar('0')));
}

void UpgradeController::finish(const QString &text)
{
    m_broadcastOn    = false;
    m_nextHeartbeatMs = 0U;
    m_txQueue.clear();
    /* 确认重启后设备立即离线重启，列表里的旧版本记录不再有效 */
    m_devices.clear();
    publishDevices();
    setState(S5_Finished, text);
    log(0, text);
    emit sessionSummary(QString("结果=成功;提示=%1;nodeId=%2;Token=0x%3;已传块=%4;总块=%5;"
                                "重传=%6;耗时=%7s;结果码=0x00")
                           .arg(text).arg((int)m_nodeId)
                           .arg(m_token, 8, 16, QChar('0'))
                           .arg(m_doneBlocks).arg(m_totalBlocks).arg(m_retries)
                           .arg(ELAPSED(m_now, m_sessionStartMs) / 1000U));
}

/* ========================================================================== */
/* 帧处理                                                                      */
/* ========================================================================== */
void UpgradeController::onFrame(quint32 id, const quint8 *d, quint8 dlc, quint32 now)
{
    quint8 cmd;
    if ((d == 0) || (dlc < 2U) || (dlc > 8U)) {
        return;
    }
    /* 设备帧一律在 BL_ID_DEV2PC(n) 段，且 Cmd_ID bit7 = 1 */
    if ((id < BL_ID_DEV2PC(1U)) || (id > BL_ID_DEV2PC(BL_NODE_ID_MAX))) {
        return;
    }
    cmd = d[0];
    if (!BL_CMD_IS_FROM_DEV(cmd)) {
        return;
    }
    m_now = now;
    m_lastFrameMs = now;

    switch (cmd) {
    case BL_CMD_ENUM_REPLY:     handleEnumReply(id, d, dlc, now);        break;
    case BL_CMD_INFO_REPORT:    handleInfoReport(d, dlc);                  break;
    case BL_CMD_READY:          handleReady(d, dlc);                       break;
    case BL_CMD_INFO_REQUEST:   handleInfoRequest(d, dlc);                 break;
    case BL_CMD_DATA_REQUEST:   handleDataRequest(d, dlc, now);             break;
    case BL_CMD_BLOCK_ACK:      handleBlockAck(d, dlc, now);               break;
    case BL_CMD_RESULT:         handleResult(d, dlc, now);                 break;
    case BL_CMD_HEARTBEAT_ACK:  handleHeartbeatAck(d, dlc);                break;
    case BL_CMD_DIAG_REPORT:    handleDiagReport(d, dlc);                   break;
    default: break;
    }
}

void UpgradeController::publishDevices()
{
    emit deviceList(m_devices);
}

void UpgradeController::finishEnumRound()
{
    int i;
    QStringList ids;
    bool online = false;

    /* 1. 老化：本轮没应答的设备从在线集合移除 */
    for (i = m_devices.size() - 1; i >= 0; i--) {
        quint8 n = m_devices.at(i).nodeId;
        if ((n < BL_NODE_ID_MIN) || (n > BL_NODE_ID_MAX) ||
            ((m_enumSeenMask & (1UL << (n - 1U))) == 0U)) {
            m_devices.removeAt(i);
        }
    }
    /* 2. 一次性重建 UI（整个收集窗口只此一次） */
    publishDevices();
    for (i = 0; i < m_devices.size(); i++) {
        ids << QString::number((int)m_devices.at(i).nodeId);
    }
    log(0, QString("枚举完成：本轮收到 %1 台 0x82（nodeId=%2），在线列表共 %3 台")
               .arg(ids.size())
               .arg(ids.isEmpty() ? QString("无") : ids.join(","))
               .arg(m_devices.size()));
    if (m_enumConflictId != 0U) {
        log(2, QString("nodeId=%1 存在 ID 冲突，开始升级已暂停；只保留一台设备在线后"
                       "点「刷新设备」即可解除").arg((int)m_enumConflictId));
    }
    csv(0, "SYS", 0U, "0x02", 0U, -1, 0, 0,
        QString("枚举完成 nodeId=%1").arg(ids.isEmpty() ? QString("无") : ids.join(",")));

    /* 3. S1 就绪判定（原 tick S1 分支的窗口到期逻辑，与状态无关地集中在此） */
    if (m_state != S1_Handshake) {
        return;
    }
    if (m_pkgOk) {
        for (i = 0; i < m_devices.size(); i++) {
            if (m_devices.at(i).nodeId == m_info.nodeId) { online = true; break; }
        }
    } else {
        online = !m_devices.isEmpty();
    }
    /* 救砖模式：包内 nodeId 无对应设备，但总线上只有一台回落默认
       Node_ID 的设备时，仍允许进入就绪态。否则会出现「0x82 已上线，
       却因一机一包判定不通过、一直广播到 120 s 握手超时」的假失败。
       多台默认 ID 设备同时在线时仍不进入就绪，避免误升级。 */
    if (m_pkgOk && !online && (m_devices.size() == 1) &&
        (m_devices.at(0).nodeId == BL_NODE_ID_DEFAULT)) {
        online = true;
        log(1, QString("[救砖模式] 包内 nodeId=%1 无对应设备，总线上仅一台默认 "
                       "nodeId=%2 设备，进入就绪并忽略 nodeId 校验；"
                       "请确保其余设备已掉电")
                   .arg((int)m_info.nodeId).arg((int)BL_NODE_ID_DEFAULT));
    }
    if (online) {
        m_broadcastOn = false;
        setState(S2_Ready, QString("设备已上线，请选择目标设备与固件包"));
        log(0, QString("枚举到目标设备，停止 0x01 广播，进入就绪"));
        emit handshakeCountdown(0);
    }
}

void UpgradeController::handleEnumReply(quint32 id, const quint8 *d, quint8 dlc, quint32 now)
{
    DeviceRow r;
    int i;
    if (dlc < 8U) {
        return;
    }
    r.nodeId    = (quint8)(id - BL_ID_DEV2PC(1U) + 1U);
    r.devType   = (quint16)d[1];
    r.hwVer     = d[2];
    r.verMajor  = d[3];
    r.verMinor  = d[4];
    r.reserved  = d[5];   /* 保留字节，不属于版本号 */
    r.snL       = get16(&d[6]);

    quint32 bit;
    if ((r.nodeId < BL_NODE_ID_MIN) || (r.nodeId > BL_NODE_ID_MAX)) {
        return;
    }
    bit = 1UL << (r.nodeId - 1U);

    if ((m_enumWindowEnd == 0U) && m_enumRoundHadReply) {
        /* 本轮收集窗口已结束才到达的 0x82（设备上线晚 / CAN 帧排队）：
           忽略即可，下一轮 0x02 会重新枚举；绝不能拿上一轮的
           m_enumSeenMask 去比对，否则会被误判成 nodeId 重复。 */
        log(1, QString("忽略收集窗口外迟到的 0x82 nodeId=%1，等下一轮 0x02 重新枚举")
                   .arg((int)r.nodeId));
        return;
    }

    /* 本轮首份 0x82：开启 50 ms 收集窗口（不在此清空列表，见 sendEnum） */
    if (!m_enumRoundHadReply) {
        m_enumRoundHadReply = true;
        m_enumWindowEnd = now + BL_T_ENUM_MS;
    }

    if ((m_enumSeenMask & bit) != 0U) {
        /* 同一轮 0x02 内同一个 nodeId 的第二份 0x82。旧版在这里静默
           return，现场「单台设备重复应答」一直被容忍；直接 fail() 会把
           会话打进 SE_Error、开始升级按钮被禁用，单台设备也无法升级。
           按内容区分「同一台重复应答」与「两台设备共用 ID」。 */
        bool same = false;
        for (i = 0; i < m_devices.size(); i++) {
            const DeviceRow &o = m_devices.at(i);
            if (o.nodeId == r.nodeId) {
                same = ((o.devType == r.devType) && (o.hwVer == r.hwVer) &&
                        (o.verMajor == r.verMajor) && (o.verMinor == r.verMinor) &&
                        (o.reserved == r.reserved) && (o.snL == r.snL));
                break;
            }
        }
        if (same) {
            /* 内容逐字节一致 → 同一台设备对本轮 0x02 的重复应答：
               0x02 在收集窗口内被重发、设备 (nodeId*2) ms 错峰、
               CAN 回环或上位机重复收帧。去重即可，不报错、不进错误态。 */
            if (m_enumDupSameCnt == 0U) {
                log(1, QString("本轮 0x02 收到 nodeId=%1 的重复 0x82（内容一致，"
                               "判为同一台设备重复应答），已去重；若现场确有多台设备，"
                               "请确保其余设备掉电").arg((int)r.nodeId));
            }
            if (m_enumDupSameCnt < 255U) { m_enumDupSameCnt++; }
            return;
        }
        /* 内容不同 → 总线上确有两台以上设备共用该 Node_ID（常见于保留区
           被抹除后全部回落默认 ID=1）。明确提示并禁止开始升级，但保持当前
           状态：掉电多余设备后点「刷新设备」即解除，不必重新握手。 */
        m_enumConflictId = r.nodeId;
        log(2, QString("检测到 nodeId=%1 冲突：同一轮 0x02 内出现两份内容不同的 0x82"
                       "（DevType/Ver/SN 不一致），说明总线上有两台以上设备共用该 ID。"
                       "已暂停开始升级；请只保留一台在线、其余掉电，或分别用 "
                       "blpack_cli boot-inject 注入唯一 nodeId 后点「刷新设备」")
                   .arg((int)r.nodeId));
        return;
    }
    m_enumSeenMask |= bit;

    /* 窗口内累积：同 ID 老记录就地更新（升级后 0x82 内容变化属正常），
       新 ID 追加。全部应答收齐后由 finishEnumRound() 一次性 publish。 */
    for (i = 0; i < m_devices.size(); i++) {
        if (m_devices.at(i).nodeId == r.nodeId) {
            m_devices[i] = r;
            return;
        }
    }
    m_devices.append(r);
    log(0, QString("设备上线 nodeId=%1 DevType=0x%2%3 HW=%4 Ver=%5.%6 SN=0x%7")
               .arg((int)r.nodeId).arg(r.devType, 4, 16, QChar('0'))
               .arg(r.devType == 0U ? QString("（空片/无有效 APP，首次烧录）") : QString())
               .arg((int)r.hwVer).arg((int)r.verMajor).arg((int)r.verMinor)
               .arg(r.snL, 4, 16, QChar('0')));
    if (r.nodeId == BL_NODE_ID_DEFAULT) {
        log(1, QString("[救砖模式] nodeId=%1 为固件默认 Node_ID（保留区未烧写/被抹除），"
                       "免注入亦可握手与升级；请只保留一台设备在线，其余设备掉电")
                   .arg((int)r.nodeId));
    }
    csv(0, "RX", id, "0x82", 0U, -1, 0, 0,
        QString("设备上线 nodeId=%1 DevType=0x%2 Ver=%3.%4")
            .arg((int)r.nodeId).arg(r.devType, 4, 16, QChar('0'))
            .arg((int)r.verMajor).arg((int)r.verMinor));
}

void UpgradeController::handleInfoReport(const quint8 *d, quint8 dlc)
{
    /* 0x83 两帧无序号：帧1 DLC=8（DevType+HW+Ver2+保留1+Size低16），
       帧2 DLC=7（Size高16+fwCrc32）。 */
    if (dlc >= 8U) {
        m_reportDevType    = d[1];
        m_reportHw         = d[2];
        m_reportVerMaj     = d[3];
        m_reportVerMin     = d[4];
        m_reportReserved   = d[5];
        m_reportSizeLo     = (quint32)get16(&d[6]);
        m_reportFrame1    = true;
        m_reportFrame2    = false;
    } else if (dlc >= 7U) {
        m_reportSizeHi     = (quint32)get16(&d[1]);
        m_reportCrc       = get32(&d[3]);
        m_reportFrame2    = true;
    } else {
        return;
    }
    m_infoReportSeen = true;   /* 0x0A0 单播通路已建立（至少一帧 0x83 到达） */
    if (!m_reportFrame1 || !m_reportFrame2) {
        return;   /* 只收到 1 帧：UI 侧重发 0x03（方案 §0 约束 3） */
    }
    m_reportFrame1 = false;
    m_reportFrame2 = false;
    emit deviceInfo(m_nodeId, (quint16)m_reportDevType, m_reportHw,
                    (int)m_reportVerMaj, (int)m_reportVerMin,
                    (m_reportSizeHi << 16U) | m_reportSizeLo, m_reportCrc);
    log(0, QString("当前 APP：DevType=0x%1 HW=%2 Ver=%3.%4 Size=%5 CRC32=0x%6")
               .arg((int)m_reportDevType, 4, 16, QChar('0')).arg((int)m_reportHw)
               .arg((int)m_reportVerMaj).arg((int)m_reportVerMin)
               .arg((m_reportSizeHi << 16U) | m_reportSizeLo)
               .arg(m_reportCrc, 8, 16, QChar('0')));
    csv(0, "RX", BL_ID_DEV2PC(m_nodeId), "0x83", 0U, -1, 0, 0,
        QString("当前 APP 版本 %1.%2")
            .arg((int)m_reportVerMaj).arg((int)m_reportVerMin));
}

void UpgradeController::handleReady(const quint8 *d, quint8 dlc)
{
    quint8 res;
    if ((dlc < 4U) || (m_state != S3_Transfer)) {
        return;
    }
    res = d[1];
    if (res != BL_RES_OK) {
        emit resultCode(res, resultText(res));
        fail(resultText(res), res);
        return;
    }
    m_hbMissLimit = BL_HB_MISS_LIMIT;   /* 擦除已完成，恢复正常心跳判据 */
    log(0, QString("收到 0x84 就绪（设备擦除 OTA 暂存区耗时 %1 ms）")
               .arg((int)get16(&d[2])));
    csv(0, "RX", BL_ID_DEV2PC(m_nodeId), "0x84", 0U, -1, 0, 0,
        QString("设备就绪"));
    if (m_phase == PH_WAIT_READY) {
        setPhase(PH_GET_INFO);
    }
}

void UpgradeController::handleInfoRequest(const quint8 *d, quint8 dlc)
{
    quint8 sub;
    if ((dlc < 2U) || (m_state != S3_Transfer)) {
        return;
    }
    if ((m_phase != PH_WAIT_READY) && (m_phase != PH_GET_INFO)) {
        return;
    }
    sub = d[1];
    if ((sub < 1U) || (sub > BL_SUB_COUNT)) {
        return;
    }
    setPhase(PH_GET_INFO);
    sendInfoReply(sub);
    csv(0, "TX", BL_ID_PC2DEV(m_nodeId), "0x05", 0U, (int)sub, 0, m_retries,
        QString("应答 Sub=%1").arg((int)sub));
    if (sub == BL_SUB_BLOCK_SIZE) {
        setPhase(PH_TRANSFER);
        log(0, QString("4 个 Sub 已应答完毕，等待设备 0x86 拉取 48 B 块"));
    }
}

void UpgradeController::handleDataRequest(const quint8 *d, quint8 dlc, quint32 now)
{
    quint32 offset;
    quint16 size;
    quint8  seq;
    if ((dlc < 8U) || (m_state != S3_Transfer) || (m_phase != PH_TRANSFER)) {
        return;
    }
    offset = get32(&d[1]);
    size   = get16(&d[5]);
    seq    = d[7];
    if ((size != BL_BLOCK_SIZE) || (seq > BL_SEQ_MAX)) {
        log(1, QString("0x86 参数非法：Size=%1 Seq=%2，已忽略").arg((int)size).arg((int)seq));
        return;
    }
    if (offset > m_fwSize) {
        log(1, QString("0x86 Offset=0x%1 超出 fwSize，已忽略")
                   .arg(offset, 8, 16, QChar('0')));
        return;
    }
    /* 0x86.Seq 是「从缺失帧序号起重发」的起始帧号，不是块号。
       Seq!=0 或同一 Offset 被重复请求都属设备侧超时/丢帧重传。 */
    if ((seq != 0U) || (m_hadReq && (offset == m_lastOffset))) {
        m_retries++;
        log(1, QString("块 %1 Offset=0x%2 Seq=%3 重传 %4/%5")
                   .arg((int)(offset / BL_BLOCK_SIZE)).arg(offset, 8, 16, QChar('0'))
                   .arg((int)seq).arg(m_retries).arg(BL_MAX_RETRY));
        if (m_retries > (int)BL_MAX_RETRY) {
            fail(QString("块 %1 连续重传超过 %2 次，已中止")
                     .arg((int)(offset / BL_BLOCK_SIZE)).arg(BL_MAX_RETRY));
            return;
        }
    }
    m_hadReq = true;
    enqueueDataFrames(offset, seq);
    m_lastProgressMs = now;
    csv(0, "RX", BL_ID_DEV2PC(m_nodeId), "0x86", offset, (int)seq, m_blockCrc,
        m_retries, QString("设备拉取块 Offset=0x%1 Size=%2")
                       .arg(offset, 8, 16, QChar('0')).arg((int)size));
}

void UpgradeController::handleBlockAck(const quint8 *d, quint8 dlc, quint32 now)
{
    quint8  seq;
    quint16 crc;
    int     blk;
    if ((dlc < 4U) || (m_state != S3_Transfer) || (m_phase != PH_TRANSFER)) {
        return;
    }
    seq = d[1];
    crc = get16(&d[2]);
    blk = (int)(m_offset / BL_BLOCK_SIZE);
    if (seq != BL_SEQ_MAX) {
        log(1, QString("0x87 Seq=%1 非整块确认标志，已忽略").arg((int)seq));
        return;
    }
    if (crc != m_blockCrc) {
        log(2, QString("块 %1 CRC16 不一致：本地 0x%2 / 设备 0x%3")
                   .arg(blk).arg(m_blockCrc, 4, 16, QChar('0'))
                   .arg(crc, 4, 16, QChar('0')));
        fail(QString("块 %1 的 CRC16 与设备回传不一致，请检查总线后重新升级").arg(blk));
        return;
    }
    m_doneBlocks = blk + 1;
    m_retries    = 0;
    m_lastProgressMs = now;
    if (m_pendingLogFrom < 0) {
        m_pendingLogFrom = blk;
    }
    m_pendingLogTo = blk;
    csv(0, "RX", BL_ID_DEV2PC(m_nodeId), "0x87", m_offset, (int)BL_SEQ_MAX,
        crc, m_retries, QString("块 %1/%2 确认").arg(m_doneBlocks).arg(m_totalBlocks));
    if (m_offset + BL_BLOCK_SIZE >= m_fwSize) {
        setPhase(PH_WAIT_RESULT);
        log(0, QString("全部 %1 块已确认，等待设备全量 CRC32 校验结果").arg(m_totalBlocks));
    }
}

QString UpgradeController::resultText(quint8 code) const
{
    switch (code) {
    case BL_RES_OK:         return QString("升级成功");
    case BL_RES_CRC_ERR:    return QString("全量 CRC32 不一致，请重新升级，请勿断电");
    case BL_RES_SIZE_ERR:   return QString("写入失败或块大小不符，检查固件包后重试");
    case BL_RES_ERASE_ERR:  return QString("设备暂存区擦除失败，请重试或返修");
    case BL_RES_TIMEOUT:    return QString("会话超时，检查心跳与总线负载后重新握手");
    case BL_RES_BUSOFF:     return QString("总线 Bus-Off，检查终端电阻与接线");
    case BL_RES_MISMATCH:   return QString("包与设备不匹配，检查一机一包与 loadAddr");
    case BL_RES_NO_SPACE:   return QString("fwSize 超过 APP 区容量（F407 384 KB / F103 108 KB）");
    case BL_RES_VER_BACK:   return QString("目标版本低于当前版本（仅旧版 BOOT 会拒绝；"
                                           "请更新 Bootloader 到 0x1155 及以上以支持回滚");
    case BL_RES_TOKEN_ERR:  return QString("会话 Token 异常，请重新握手生成新会话");
    case BL_RES_APPINFO_ERR:return QString("设备信息区写入失败，禁止重启，请重新升级");
    default:                return QString("未知结果码 0x") +
                                     QString::number((int)code, 16).toUpper();
    }
}

void UpgradeController::handleResult(const quint8 *d, quint8 dlc, quint32 now)
{
    quint8  res;
    quint32 recvSize, padded;
    if (dlc < 6U) {
        return;
    }
    /* 会话已收尾后，设备可能因 30 s 无有效帧保活超时补发 0x88(0x04)。
       必须忽略，否则会二次 fail() 并重复生成一份「会话结束/落盘日志」。 */
    if ((m_state == S5_Finished) || (m_state == SE_Error) ||
        (m_state == S0_Disconnected)) {
        return;
    }
    res      = d[1];
    recvSize = get32(&d[2]);
    m_lastResult = res;
    emit resultCode(res, resultText(res));
    csv((res == BL_RES_OK) ? 0 : 2, "RX", BL_ID_DEV2PC(m_nodeId), "0x88",
        m_lastOffset, -1, 0, m_retries,
        QString("结果码=0x%1 RecvSize=%2").arg(res, 2, 16, QChar('0')).arg(recvSize));
    if (res != BL_RES_OK) {
        fail(resultText(res), res);
        return;
    }
    /* 设备按 48 B 整块写入暂存区，末块不足部分按 0xFF 补齐，
       故 0x88.RecvSize = ceil(fwSize/48)*48；上位机原来用净 fwSize 严格相等比较，
       在 fwSize 非 48 整数倍时把「升级成功」误判为 0x02 大小错误。 */
    padded = BL_PADDED_SIZE(m_fwSize);
    if ((recvSize != m_fwSize) && (recvSize != padded)) {
        fail(QString("0x88 RecvSize=%1 与 fwSize=%2（含补齐应为 %3）不一致")
                 .arg(recvSize).arg(m_fwSize).arg(padded),
             BL_RES_SIZE_ERR);
        return;
    }
    log(0, QString("0x88(0x00) 升级成功，RecvSize=%1（fwSize=%2，末块补齐 %3 字节），"
                   "等待上位机确认重启")
               .arg(recvSize).arg(m_fwSize).arg(padded - m_fwSize));
    setState(S4_Confirm, QString("固件校验通过，请确认重启设备"));
    emit requestRebootConfirm(recvSize);
    (void)now;
}

void UpgradeController::handleHeartbeatAck(const quint8 *d, quint8 dlc)
{
    int activeCh;
    if (dlc < 3U) {
        return;
    }
    /* bl_fsm.c::fsm_send_heartbeat() → payload[0]=state, payload[1]=activeCh
       经 bl_can_send_cmd() 后即 data[1]=state, data[2]=activeCh(0=CAN1/1=CAN2) */
    activeCh = (int)d[2] + 1;      /* 转成 1=CAN1 / 2=CAN2 展示 */
    m_hbMiss = 0;
    m_hbMissLimit = BL_HB_MISS_LIMIT;   /* 设备已能应答，结束擦除宽限期 */
    emit heartbeatInfo(activeCh, (activeCh == 1));
}

void UpgradeController::emitDetail(quint32 offset, quint8 seq, quint16 blockCrc)
{
    emit detailText(QString("Offset 0x%1  Seq %2..%3  BlockCrc16 0x%4  Token 0x%5")
                        .arg(offset, 8, 16, QChar('0'))
                        .arg((int)seq).arg((int)BL_SEQ_MAX)
                        .arg(blockCrc, 4, 16, QChar('0'))
                        .arg(m_token, 8, 16, QChar('0')));
}

/* ========================================================================== */
/* 日志 / CSV                                                                 */
/* ========================================================================== */
void UpgradeController::csv(int level, const QString &dir, quint32 canId,
                            const QString &cmd, quint32 offset, int seq,
                            quint16 blockCrc, int retry, const QString &detail)
{
    /* timestamp,level,session_token,channel,node_id,dir,can_id,cmd,
       offset,seq,block_crc16,retry,detail */
    static const char *lv[] = { "INFO", "WARN", "ERROR" };
    QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz") +
        "," + QString(lv[level]) +
        ",0x" + QString::number(m_token, 16).toUpper() +
        "," + m_channelLabel +
        "," + QString::number((int)m_nodeId) +
        "," + dir +
        ",0x" + QString::number(canId, 16).toUpper() +
        "," + cmd +
        ",0x" + QString::number(offset, 16).toUpper() +
        "," + (seq < 0 ? QString("") : QString::number(seq)) +
        ",0x" + QString::number(blockCrc, 16).toUpper() +
        "," + QString::number(retry) +
        ",\"" + QString(detail).replace(QString("\""), QString("\"\"")) + "\"";
    emit csvRow(line);
}

void UpgradeController::log(int level, const QString &text)
{
    emit logLine(level, text);
}

void UpgradeController::flushBlockLog(quint32 now)
{
    if ((m_pendingLogFrom >= 0) && (m_pendingLogTo >= m_pendingLogFrom)) {
        log(0, QString("块 %1~%2 / %3 已完成（CRC16 校验通过）")
                   .arg(m_pendingLogFrom).arg(m_pendingLogTo).arg(m_totalBlocks));
        m_pendingLogFrom = -1;
        m_pendingLogTo   = -1;
    }
    (void)now;
}

/* ========================================================================== */
/* 定时调度（worker 主循环每 1 ms 调用）                                       */
/* ========================================================================== */
void UpgradeController::tick(quint32 now)
{
    m_now = now;
    flushTxQueue(now);

    /* 每轮 0x02 枚举的收集窗口到期：老化 + 一次性发布 + S1 就绪判定。
       与握手/就绪/错误态无关，因此放在 tick 顶部全局生效。 */
    if ((m_enumWindowEnd != 0U) && DUE(now, m_enumWindowEnd)) {
        m_enumWindowEnd = 0U;
        finishEnumRound();
    }
    /* 无应答探测：本轮 0x02 后 100 ms 内一份 0x82 都没有 → 设备已离线，
       清空列表，避免陈旧记录残留。有应答时由上面的窗口负责老化。 */
    if ((m_enumProbeEnd != 0U) && DUE(now, m_enumProbeEnd)) {
        m_enumProbeEnd = 0U;
        if (!m_enumRoundHadReply && !m_devices.isEmpty()) {
            m_devices.clear();
            publishDevices();
            log(0, QString("本轮枚举未收到 0x82，设备已离线，在线设备列表已清空"));
        }
    }

    /* 诊断应答超时：把"静默"变成明确结论，避免反复点按钮仍无反馈 */
    if (m_diagWait && (ELAPSED(now, m_diagReqMs) >= 1500U)) {
        int got = 0, k;
        m_diagWait = false;
        for (k = 0; k < 5; k++) {
            if ((m_diagMask & (1U << k)) != 0U) { got++; }
        }
        if (got == 0) {
            log(2, QString("设备诊断：1.5 s 内未收到任何 0x8E。0x0E 与 0x02 走同一条 "
                          "0x09F 广播通路，若 0x02/0x82 正常，则设备里没有 0x0E 处理程序 "
                          "—— 仍是旧 BOOT 或未真复位，请重烧最新 .bin 并断电上电"));
        } else {
            quint32 tag = get32(&m_diag[0]);
            quint32 abi = (quint32)get16(&m_diag[4]);
            log(2, QString("设备诊断：1.5 s 内只收到 %1/5 帧 0x8E —— "
                          "设备连发多帧时后续帧丢失（GD32 CAN 发送邮箱复用）。"
                          "请重烧 13:15 版 .bin（BuildTag>=0x1153）")
                       .arg(got));
            if ((m_diagMask & 1U) != 0U) {
                log(0, QString("设备诊断（部分快照 Sub=0）：BuildTag=0x%1 ABI=0x%2 "
                              "nodeId=%3 活动通道=%4")
                           .arg(tag, 8, 16, QChar('0')).arg(abi, 4, 16, QChar('0'))
                           .arg((int)m_diag[6])
                           .arg(m_diag[7] == 0xFFU ? QString("未绑定")
                                                    : QString::number((int)m_diag[7])));
            }
        }
        csv(2, "SYS", 0U, "0x0E", 0U, -1, 0, 0,
            QString("设备诊断超时（%1/5 帧）").arg(got));
    }

    /* --- S1：20 ms 广播 / 1 s 枚举 / 50 ms 收集窗口 / 120 s 倒计时 --- */
    if (m_state == S1_Handshake) {
        if (m_broadcastOn && ELAPSED(now, m_nextBroadcastMs) >= 20U) {
            sendTerminate();
            m_nextBroadcastMs = now;
        }
        if ((ELAPSED(now, m_nextEnumMs) >= 1000U) && (m_enumWindowEnd == 0U)) {
            sendEnum();
            m_nextEnumMs = now;
        }
        /* 收集窗口到期处理已统一放到 tick 顶部的 finishEnumRound()，
           避免 S1 与 S2 各写一份、且保证就绪态刷新枚举也能正确老化。 */
        quint32 used = ELAPSED(now, m_handshakeStart);
        if (used >= BL_T_HANDSHAKE_MS) {
            m_broadcastOn = false;
            emit handshakeCountdown(0);
            fail(QString("握手超时（%1 s）：未检测到设备，请重新复位，检查所选通道与 120 Ω 终端电阻")
                     .arg(BL_T_HANDSHAKE_MS / 1000U));
        }
    }

    /* --- S3/S4：1 s 心跳（必发），连续 3 次无 0x8B 判 SE --- */
    if (((m_state == S3_Transfer) || (m_state == S4_Confirm)) &&
        (m_nextHeartbeatMs != 0U) && DUE(now, m_nextHeartbeatMs)) {
        sendHeartbeat();
        m_hbCount++;
        m_hbMiss++;
        m_nextHeartbeatMs = now + BL_T_HEARTBEAT_MS;
        if (m_hbMiss >= m_hbMissLimit) {
            if (m_phase == PH_WAIT_READY) {
                fail(QString("连续 %1 次心跳无 0x8B 且始终未收到 0x84："
                             "设备未完成 OTA 暂存区擦除（检查 Flash 扇区编码与擦除耗时），"
                             "或 0x04 未到达；请用诊断页抓原始帧确认总线上是否有 0x84")
                         .arg(m_hbMissLimit));
            } else {
                fail(QString("连续 %1 次心跳无 0x8B 应答，检查总线与设备状态")
                         .arg(m_hbMissLimit));
            }
        }
    }

    /* --- 30 s 会话保活（与设备 T_SESSION 对齐） --- */
    if (((m_state == S3_Transfer) || (m_state == S4_Confirm)) &&
        (ELAPSED(now, m_lastFrameMs) >= BL_T_SESSION_MS)) {
        fail(QString("30 s 未收到设备有效帧，会话超时，请重新握手"));
    }

    /* --- 100 ms UI 节流 + 速率窗口 --- */
    if (ELAPSED(now, m_lastUiMs) >= 100U) {
        m_lastUiMs = now;
        if (m_state == S1_Handshake) {
            quint32 used = ELAPSED(now, m_handshakeStart);
            quint32 left = (used >= BL_T_HANDSHAKE_MS) ? 0U :
                           (BL_T_HANDSHAKE_MS - used) / 1000U;
            emit handshakeCountdown((int)left);
        }
        if (ELAPSED(now, m_windowStartMs) >= 1000U) {
            quint32 ms = ELAPSED(now, m_windowStartMs);
            m_rateKBs = (double)m_bytesInWindow / 1024.0 / ((double)ms / 1000.0);
            m_bytesInWindow = 0U;
            m_windowStartMs = now;
        }
        int eta = 0;
        if ((m_rateKBs > 0.01) && (m_totalBlocks > m_doneBlocks)) {
            eta = (int)(((double)(m_totalBlocks - m_doneBlocks) * BL_BLOCK_SIZE) /
                        1024.0 / m_rateKBs);
        }
        emit progress(m_doneBlocks, m_totalBlocks, m_rateKBs, m_retries, eta);
        flushBlockLog(now);
    }
}
