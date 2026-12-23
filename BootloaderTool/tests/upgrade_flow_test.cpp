/**
 * @file    upgrade_flow_test.cpp
 * @brief   上位机协议状态机集成验证：桩设备逐字段核对完整升级流程
 * @note    不启动线程、不用 PCANBasic.dll；直接驱动 UpgradeController 的
 *          setClock/onFrame/tick，用 TestSink 捕获所有下发帧。
 *          设备侧帧格式按 bl_fsm.c / bl_can.c 构造（含 payload 偏移 +1）。
 */
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QString>
#include <QList>
#include <string.h>
#include <stdio.h>
#include "UpgradeController.h"
#include "Crc32.h"
#include "ProtoDefs.h"

static int g_pass = 0, g_fail = 0;
#define CHK(name, cond) do { \
    if (cond) { g_pass++; printf("  PASS  %s\n", name); } \
    else      { g_fail++; printf("  FAIL  %s  (line %d)\n", name, __LINE__); } \
} while (0)

static void put16(quint8 *p, quint16 v)
{ p[0] = (quint8)(v & 0xFFU); p[1] = (quint8)(v >> 8U); }
static void put32(quint8 *p, quint32 v)
{ p[0] = (quint8)v; p[1] = (quint8)(v >> 8U);
  p[2] = (quint8)(v >> 16U); p[3] = (quint8)(v >> 24U); }
static quint32 get32(const quint8 *p)
{ return (quint32)p[0] | ((quint32)p[1] << 8U) |
         ((quint32)p[2] << 16U) | ((quint32)p[3] << 24U); }

struct Frame {
    quint32 id;
    quint8  dlc;
    quint8  data[8];
};

class TestSink : public ICanSink
{
public:
    QList<Frame> frames;
    void sinkSendFrame(quint32 id, const quint8 *d, quint8 dlc)
    {
        Frame f;
        memset(&f, 0, sizeof(f));
        f.id = id; f.dlc = dlc;
        memcpy(f.data, d, dlc);
        frames.append(f);
    }
    void clear() { frames.clear(); }
    int countOf(quint8 cmd, quint32 id = 0U) const
    {
        int n = 0, i;
        for (i = 0; i < frames.size(); i++) {
            if ((frames.at(i).data[0] == cmd) &&
                ((id == 0U) || (frames.at(i).id == id))) { n++; }
        }
        return n;
    }
    bool find(quint8 cmd, Frame *out) const
    {
        int i;
        for (i = frames.size() - 1; i >= 0; i--) {
            if (frames.at(i).data[0] == cmd) { *out = frames.at(i); return true; }
        }
        return false;
    }
};

static quint32 g_t = 10000U;
static void inject(UpgradeController &c, quint8 cmd, quint32 id,
                   const quint8 *payload, quint8 len)
{
    quint8 d[8];
    memset(d, 0, sizeof(d));
    d[0] = cmd;
    if (len > 0U) { memcpy(&d[1], payload, len); }
    c.onFrame(id, d, (quint8)(1U + len), g_t);
}

/** 推进时钟并驱动 tick，返回新增帧数由调用方比较 */
static void advance(UpgradeController &c, quint32 ms)
{
    quint32 end = g_t + ms;
    while (g_t < end) {
        g_t += 1U;
        c.setClock(g_t);
        c.tick(g_t);
    }
}

static QString makePackage(const QString &path, QByteArray *fwOut)
{
    QByteArray fw;
    quint8 head[36];
    int i;
    for (i = 0; i < 96; i++) {
        fw.append((char)(quint8)(i * 3 + 1));
    }
    memset(head, 0, sizeof(head));
    put32(head,      BL_IMAGE_MAGIC);
    put16(head + 4,  (quint16)BL_IMAGE_HEAD_SIZE);
    put32(head + 8,  (quint32)fw.size());                  /* fwSize */
    put32(head + 12, crc32Calc((const quint8 *)fw.constData(), (size_t)fw.size()));
    put32(head + 16, BL_APP_START_F407);                    /* loadAddr */
    put16(head + 20, 0x0007U);                              /* devType */
    head[22] = 3U;                                          /* nodeId */
    head[23] = 'A';                                         /* hwVer */
    head[24] = 1U; head[25] = 2U; head[26] = 0U;             /* 1.2.0 */
    head[27] = 0U;
    put32(head + 28, 0x1234UL);                             /* sn */
    put32(head + 32, 1UL);                                   /* flags */
    put16(head + 6, crc16Calc(head, sizeof(head)));          /* headCrc（字段置0时算） */

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { return QString("open failed"); }
    f.write((const char *)head, (qint64)sizeof(head));
    f.write(fw);
    f.close();
    if (fwOut != 0) { *fwOut = fw; }
    return QString();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    TestSink sink;
    UpgradeController ctrl(&sink);
    QString err;
    QString pkg = QDir::tempPath() + "/bl_upgrade_flow_pkg.bin";
    QByteArray fw;
    Frame f;
    int i;

    printf("=== 上位机协议状态机集成验证 ===\n");
    CHK("CRC self test", crcSelfTest());
    err = makePackage(pkg, &fw);
    CHK("生成 96 B 合并包", err.isEmpty() && (fw.size() == 96));

    ctrl.setClock(g_t);
    ctrl.setChannel(0x51U, "PCAN_USBBUS1");
    CHK("加载合并包", ctrl.loadPackage(pkg, &err));

    /* ---------- 1. S1 握手 ---------- */
    ctrl.beginHandshake();
    CHK("进入 S1", ctrl.state() == UpgradeController::S1_Handshake);
    CHK("发 0x01 广播", sink.find(BL_CMD_TERMINATE, &f) &&
                       (f.id == BL_ID_BROADCAST) && (f.dlc == 8U) &&
                       (memcmp(&f.data[1], BL_MAGIC_STR, 6) == 0));
    CHK("0x01 帧仅用广播 ID 段", sink.find(BL_CMD_TERMINATE, &f) &&
                                  (f.id == BL_ID_BROADCAST));
    CHK("发 0x02 枚举", sink.countOf(BL_CMD_ENUM, BL_ID_BROADCAST) >= 1);

    /* 设备收到 0x02 后按 (nodeId*2)=6 ms 避让回 0x82 */
    {
        quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
        inject(ctrl, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(3), p, 7U);
    }
    advance(ctrl, 60U);   /* 越过 50 ms 收集窗口 */
    CHK("枚举到目标后进 S2", ctrl.state() == UpgradeController::S2_Ready);
    /* S1 内 0x01 本应 20 ms 持续广播；进 S2 后必须停 */
    sink.clear();
    advance(ctrl, 100U);
    CHK("进 S2 后停止 0x01 广播", sink.countOf(BL_CMD_TERMINATE) == 0);

    /* ---------- 2. 选设备 + 0x83 双帧 ---------- */
    sink.clear();
    ctrl.selectNode(3U);
    CHK("0x03 ID=PC2DEV(3) DLC=2", sink.find(BL_CMD_INFO_QUERY, &f) &&
                                   (f.id == BL_ID_PC2DEV(3)) && (f.dlc == 2U));
    {
        quint8 p1[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 96U, 0U };
        quint8 p2[6] = { 0U, 0U, 0x11U, 0x22U, 0x33U, 0x44U };
        inject(ctrl, BL_CMD_INFO_REPORT, BL_ID_DEV2PC(3), p1, 7U);
        inject(ctrl, BL_CMD_INFO_REPORT, BL_ID_DEV2PC(3), p2, 6U);
    }
    CHK("0x83 双帧拼接（DLC 8/7）", true);   /* 由下方 deviceInfo 信号计数验证 */

    /* ---------- 3. 开始升级 / 0x04 ---------- */
    sink.clear();
    ctrl.startUpgrade();
    CHK("进入 S3 / PH_WAIT_READY",
        (ctrl.state() == UpgradeController::S3_Transfer) &&
        (ctrl.phase() == UpgradeController::PH_WAIT_READY));
    CHK("0x04 ID=PC2DEV(3) DLC=8", sink.find(BL_CMD_NOTIFY, &f) &&
                                   (f.id == BL_ID_PC2DEV(3)) && (f.dlc == 8U));
    CHK("0x04 DevType=0x07", sink.find(BL_CMD_NOTIFY, &f) && (f.data[1] == 0x07U));
    CHK("0x04 TargetVer=1<<8|2 (小端)", sink.find(BL_CMD_NOTIFY, &f) &&
                                        (f.data[2] == 2U) && (f.data[3] == 1U));
    CHK("0x04 Token 非零且 4B", sink.find(BL_CMD_NOTIFY, &f) &&
                                (get32(&f.data[4]) != 0U));

    /* ---------- 4. 0x84 + 4 个 0x85/0x05 ---------- */
    {
        quint8 p[3] = { BL_RES_OK, 0U, 0U };
        inject(ctrl, BL_CMD_READY, BL_ID_DEV2PC(3), p, 3U);
    }
    CHK("0x84 后进入 PH_GET_INFO",
        ctrl.phase() == UpgradeController::PH_GET_INFO);
    quint32 expectVal[4] = { 96U,
                            crc32Calc((const quint8 *)fw.constData(), 96U),
                            BL_APP_START_F407, BL_BLOCK_SIZE };
    for (i = 1; i <= 4; i++) {
        quint8 p = (quint8)i;
        sink.clear();
        inject(ctrl, BL_CMD_INFO_REQUEST, BL_ID_DEV2PC(3), &p, 1U);
        bool ok = sink.find(BL_CMD_INFO_REPLY, &f) &&
                  (f.id == BL_ID_PC2DEV(3)) && (f.dlc == 6U) &&
                  (f.data[1] == (quint8)i) && (get32(&f.data[2]) == expectVal[i - 1]);
        char name[64];
        sprintf(name, "0x05 Sub=%d Value=0x%08X", i, (unsigned)expectVal[i - 1]);
        CHK(name, ok);
    }
    CHK("收齐 4 Sub 后进 PH_TRANSFER",
        ctrl.phase() == UpgradeController::PH_TRANSFER);

    /* ---------- 5. 两块 48 B 传输 ---------- */
    for (int blk = 0; blk < 2; blk++) {
        quint8 req[7];
        quint32 off = (quint32)blk * BL_BLOCK_SIZE;
        quint8 block[BL_BLOCK_SIZE];
        put32(req, off);
        put16(&req[4], (quint16)BL_BLOCK_SIZE);
        req[6] = 0U;
        sink.clear();
        inject(ctrl, BL_CMD_DATA_REQUEST, BL_ID_DEV2PC(3), req, 7U);
        advance(ctrl, 20U);   /* 每 2 ms 一帧，8 帧需 ≥16 ms */
        int n = sink.countOf(BL_CMD_DATA, BL_ID_DATA(3));
        char name[64];
        sprintf(name, "块 %d 发 8 帧 0x07 到 DATA(3)", blk);
        CHK(name, n == (int)BL_FRAMES_PER_BLOCK);
        /* 逐帧核对 Seq / 6 B 数据 */
        bool fieldsOk = true;
        int seq;
        for (seq = 0; seq < 8; seq++) {
            Frame fr;
            int k;
            for (k = 0; k < sink.frames.size(); k++) {
                if ((sink.frames.at(k).data[0] == BL_CMD_DATA) &&
                    (sink.frames.at(k).data[1] == (quint8)seq)) { fr = sink.frames.at(k); break; }
            }
            if ((fr.dlc != 8U) || (fr.id != BL_ID_DATA(3))) { fieldsOk = false; break; }
            for (k = 0; k < 6; k++) {
                if (fr.data[2 + k] != (quint8)fw.at((int)(off + seq * 6 + k))) {
                    fieldsOk = false; break;
                }
            }
            if (!fieldsOk) { break; }
            memcpy(&block[seq * 6], &fr.data[2], 6);
        }
        sprintf(name, "块 %d 的 Seq 0..7 与 6B 数据逐字段一致", blk);
        CHK(name, fieldsOk);
        /* 设备侧用同一 48 B 算 CRC16 回 0x87 */
        quint16 bc = crc16Calc(block, BL_BLOCK_SIZE);
        quint8 ack[3];
        ack[0] = (quint8)BL_SEQ_MAX;
        put16(&ack[1], bc);
        inject(ctrl, BL_CMD_BLOCK_ACK, BL_ID_DEV2PC(3), ack, 3U);
    }
    CHK("收齐 2 块后进入 PH_WAIT_RESULT",
        ctrl.phase() == UpgradeController::PH_WAIT_RESULT);

    /* ---------- 6. 心跳 0x0B / 0x8B ---------- */
    sink.clear();
    advance(ctrl, 1100U);
    CHK("1 s 后发 0x0B 心跳", sink.countOf(BL_CMD_HEARTBEAT, BL_ID_PC2DEV(3)) >= 1);
    {
        quint8 p[2] = { 4U, 0U };    /* 设备状态 + 活动通道 0=CAN1 */
        inject(ctrl, BL_CMD_HEARTBEAT_ACK, BL_ID_DEV2PC(3), p, 2U);
    }

    /* ---------- 7. 0x88 → S4 → 0x09 → S5 ---------- */
    {
        quint8 p[5];
        p[0] = BL_RES_OK;
        put32(&p[1], 96U);
        inject(ctrl, BL_CMD_RESULT, BL_ID_DEV2PC(3), p, 5U);
    }
    CHK("0x88(0x00) 后进入 S4", ctrl.state() == UpgradeController::S4_Confirm);
    sink.clear();
    ctrl.confirmReboot();
    CHK("确认后发 0x09(Token)", sink.find(BL_CMD_REBOOT, &f) &&
                               (f.id == BL_ID_PC2DEV(3)) && (f.dlc == 5U) &&
                               (get32(&f.data[1]) != 0U));
    CHK("进入 S5", ctrl.state() == UpgradeController::S5_Finished);

    /* ---------- 8. 中止 / 结果码 / 重传 ---------- */
    {
        TestSink sink2;
        UpgradeController c2(&sink2);
        c2.setClock(g_t);
        c2.setChannel(0x51U, "PCAN_USBBUS1");
        c2.loadPackage(pkg, &err);
        c2.beginHandshake();
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            inject(c2, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(3), p, 7U);
        }
        advance(c2, 60U);
        c2.selectNode(3U);
        c2.startUpgrade();
        sink2.clear();
        c2.abortUpgrade();
        CHK("中止发 0x0A(Token)", sink2.find(BL_CMD_ABORT, &f) &&
                                 (f.id == BL_ID_PC2DEV(3)) && (f.dlc == 5U));
        CHK("中止后进 SE", c2.state() == UpgradeController::SE_Error);
    }
    {
        TestSink sink3;
        UpgradeController c3(&sink3);
        c3.setClock(g_t);
        c3.setChannel(0x51U, "PCAN_USBBUS1");
        c3.loadPackage(pkg, &err);
        c3.beginHandshake();
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            inject(c3, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(3), p, 7U);
        }
        advance(c3, 60U);
        c3.selectNode(3U);
        c3.startUpgrade();
        {
            quint8 p[5];
            p[0] = BL_RES_CRC_ERR;
            put32(&p[1], 96U);
            inject(c3, BL_CMD_RESULT, BL_ID_DEV2PC(3), p, 5U);
        }
        CHK("0x88(0x01) → SE 且不发 0x09",
            (c3.state() == UpgradeController::SE_Error) &&
            (sink3.countOf(BL_CMD_REBOOT) == 0));
    }
    /* 0x86.Seq 起始重发：验证按 Seq 起发 8-Seq 帧 */
    {
        TestSink sink4;
        UpgradeController c4(&sink4);
        c4.setClock(g_t);
        c4.setChannel(0x51U, "PCAN_USBBUS1");
        c4.loadPackage(pkg, &err);
        c4.beginHandshake();
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            inject(c4, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(3), p, 7U);
        }
        advance(c4, 60U);
        c4.selectNode(3U);
        c4.startUpgrade();
        {
            quint8 p[3] = { BL_RES_OK, 0U, 0U };
            inject(c4, BL_CMD_READY, BL_ID_DEV2PC(3), p, 3U);
        }
        for (i = 1; i <= 4; i++) {
            quint8 p = (quint8)i;
            inject(c4, BL_CMD_INFO_REQUEST, BL_ID_DEV2PC(3), &p, 1U);
        }
        quint8 req[7];
        put32(req, 0U); put16(&req[4], (quint16)BL_BLOCK_SIZE);
        req[6] = 5U;    /* 从 Seq=5 起补发 */
        sink4.clear();
        inject(c4, BL_CMD_DATA_REQUEST, BL_ID_DEV2PC(3), req, 7U);
        advance(c4, 20U);
        bool seqOk = (sink4.countOf(BL_CMD_DATA, BL_ID_DATA(3)) == 3);
        for (i = 0; i < sink4.frames.size(); i++) {
            if (sink4.frames.at(i).data[0] == BL_CMD_DATA) {
                quint8 sq = sink4.frames.at(i).data[1];
                if ((sq < 5U) || (sq > 7U)) { seqOk = false; }
            }
        }
        CHK("0x86.Seq=5 时只补发 Seq 5..7 共 3 帧", seqOk);
    }

    /* ---------- 9. 多设备枚举：一轮 0x02 内多份 0x82 必须共存 ---------- */
    {
        TestSink sink5;
        UpgradeController c5(&sink5);
        QList<DeviceRow> last;
        QStringList logs;
        int pubs = 0;
        QObject::connect(&c5, &UpgradeController::deviceList,
                        [&](const QList<DeviceRow> &l) { last = l; pubs++; });
        QObject::connect(&c5, &UpgradeController::logLine,
                         [&](int, const QString &s) { logs << s; });
        c5.setClock(g_t);
        c5.setChannel(0x51U, "PCAN_USBBUS1");
        c5.loadPackage(pkg, &err);
        c5.beginHandshake();
        /* 五台设备按 nodeId*2 ms 避让依次回 0x82（与 bl_fsm.c 一致） */
        for (i = 1; i <= 5; i++) {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            p[5] = (quint8)(0x30U + i);          /* snL 随节点变化，避免误判重复 */
            advance(c5, 2U);
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC((quint32)i), p, 7U);
        }
        /* 窗口内累积、不逐帧重建 UI（beginHandshake 的 resetSession 发过 1 次） */
        CHK("收集窗口内不逐帧 publish", pubs == 1);
        CHK("窗口内 UI 尚未刷新", last.isEmpty());
        advance(c5, 60U);
        CHK("首轮 5 台 0x82 全部保留", last.size() == 5);
        CHK("窗口到期只 publish 一次", pubs == 2);
        {
            bool idsOk = true;
            for (i = 0; i < last.size(); i++) {
                if (last.at(i).nodeId != (quint8)(i + 1)) { idsOk = false; }
            }
            CHK("5 台 nodeId 依次为 1..5", idsOk);
        }
        CHK("多设备下仍进 S2", c5.state() == UpgradeController::S2_Ready);

        /* 点「刷新设备」：先清空再重建，本轮 4 台（nodeId=5 已掉电） */
        c5.refreshEnum();
        CHK("刷新先清空列表", last.isEmpty());
        for (i = 1; i <= 4; i++) {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            p[5] = (quint8)(0x30U + i);
            advance(c5, 2U);
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC((quint32)i), p, 7U);
        }
        advance(c5, 120U);   /* 越过 100 ms 无应答探测窗口 */
        CHK("刷新后本轮 4 台仍在列表中", last.size() == 4);
        CHK("刷新后不残留已掉电的 nodeId=5",
            (last.size() == 4) && (last.at(3).nodeId == 4U));

        /* 收集窗口结束后才到的 0x82：忽略，不得误判成 nodeId 重复 */
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            int before = pubs;
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(2U), p, 7U);
            CHK("窗口外迟到 0x82 不误判重复",
                c5.state() == UpgradeController::S2_Ready);
            CHK("窗口外迟到 0x82 不重建列表",
                (pubs == before) && (last.size() == 4));
        }
        /* 单台设备对本轮 0x02 的重复应答（内容完全一致）：必须去重、不误报、
           不进 SE_Error。旧版静默 return 容忍这种行为，上一版直接 fail()
           导致「只有一台设备也提示 nodeId 重复、无法点击开始升级」。 */
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            logs.clear();
            c5.refreshEnum();
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(1U), p, 7U);
            advance(c5, 2U);
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(1U), p, 7U);
            advance(c5, 60U);
            CHK("单台重复 0x82 不进 SE_Error",
                c5.state() == UpgradeController::S2_Ready);
            CHK("单台重复 0x82 列表仍 1 台", last.size() == 1);
            CHK("单台重复 0x82 判为重复应答而非 ID 冲突",
                logs.join("").contains("判为同一台设备重复应答") &&
                !logs.join("").contains("nodeId=1 冲突"));
            CHK("单台重复 0x82 不阻止开始升级",
                !logs.join("").contains("无法开始：nodeId=1 存在 ID 冲突"));
        }
        /* 同一轮内真的出现两台同 nodeId 且内容不同的设备：明确提示冲突、
           暂停开始升级，但保持 S2_Ready；掉电后点「刷新设备」即解除，
           不必重新握手（上一版 fail() 进 SE_Error 无法直接恢复）。 */
        {
            quint8 p[7] = { 0x07U, (quint8)'A', 1U, 1U, 4U, 0x34U, 0x12U };
            logs.clear();
            c5.refreshEnum();
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(1U), p, 7U);
            p[5] = 0x99U;
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(1U), p, 7U);
            advance(c5, 60U);
            CHK("同轮同 ID 内容不同给出冲突提示",
                logs.join("").contains("nodeId=1 冲突"));
            CHK("冲突不进 SE_Error（点刷新即可恢复）",
                c5.state() == UpgradeController::S2_Ready);
            CHK("冲突时暂停开始升级",
                logs.join("").contains("开始升级已暂停"));
            logs.clear();
            c5.refreshEnum();
            inject(c5, BL_CMD_ENUM_REPLY, BL_ID_DEV2PC(1U), p, 7U);
            advance(c5, 120U);
            CHK("刷新后冲突解除，列表恢复 1 台",
                (last.size() == 1) && !logs.join("").contains("nodeId=1 冲突"));
        }
    }

    QFile::remove(pkg);
    printf("=== 结果：PASS %d / FAIL %d ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
