/**
 * @file    can_worker_test.cpp
 * @brief   worker 线程端到端验证：命令队列 → 协议状态机 → PCAN 桩 → 帧注入
 */
#include <QCoreApplication>
#include <QLibrary>
#include <QElapsedTimer>
#include <QThread>
#include <QString>
#include <stdio.h>
#include "CanWorker.h"
#include "UpgradeController.h"
#include "PCANBasic.h"
#include "ProtoDefs.h"

static int g_pass = 0, g_fail = 0;
#define CHK(name, cond) do { \
    if (cond) { g_pass++; printf("  PASS  %s\n", name); } \
    else      { g_fail++; printf("  FAIL  %s  (line %d)\n", name, __LINE__); } \
} while (0)

typedef void (*PfnReset)(void);
typedef void (*PfnPushRx)(DWORD, BYTE, BYTE, const BYTE *);
typedef int  (*PfnTxCount)(void);
typedef int  (*PfnTxAt)(int, TPCANMsg *);
typedef void (*PfnResetTx)(void);

static PfnReset    mkReset = 0;
static PfnPushRx   mkPush  = 0;
static PfnTxCount  mkCount = 0;
static PfnTxAt     mkAt    = 0;
static PfnResetTx  mkResetTx = 0;

static void pump(int ms)
{
    QElapsedTimer et;
    et.start();
    while (et.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
}

static int txCmdCount(quint8 cmd, quint32 id = 0U)
{
    int n = mkCount(), i, c = 0;
    TPCANMsg m;
    for (i = 0; i < n; i++) {
        if (mkAt(i, &m) && (m.DATA[0] == cmd) && ((id == 0U) || (m.ID == id))) { c++; }
    }
    return c;
}

static void post(CanWorker &w, CanWorker::CommandType t, quint32 u32 = 0U,
                const QString &text = QString())
{
    CanWorker::Command c;
    c.type = t; c.u32 = u32; c.text = text;
    w.postCommand(c);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QString dll = QCoreApplication::applicationDirPath() + "/../pcan_mock.dll";
    QLibrary lib(dll);
    int lastState = -1;
    bool opened = false;

    printf("=== CanWorker 线程端到端验证 ===\n");
    CHK("加载 mock dll", lib.load());
    mkReset   = (PfnReset)lib.resolve("Mock_Reset");
    mkPush    = (PfnPushRx)lib.resolve("Mock_PushRx");
    mkCount   = (PfnTxCount)lib.resolve("Mock_GetTxCount");
    mkAt      = (PfnTxAt)lib.resolve("Mock_GetTxAt");
    mkResetTx = (PfnResetTx)lib.resolve("Mock_ResetTx");
    CHK("解析 mock 导出符号", mkReset && mkPush && mkCount && mkAt && mkResetTx);
    if (!mkReset) { return 1; }
    mkReset();

    CanWorker w;
    QObject::connect(&w, &CanWorker::channelOpened,
                     [&](bool ok, const QString &) {
                         opened = ok;
                         if (ok) { post(w, CanWorker::CmdBeginHandshake); }
                     });   /* 模拟 MainWindow::onChannelOpened 的动作 */
    QObject::connect(w.controller(), &UpgradeController::stateChanged,
                     [&](int st, const QString &) { lastState = st; });
    w.start();

    post(w, CanWorker::CmdLoad, 0U, dll);
    pump(80);
    post(w, CanWorker::CmdOpen, 0x51U, QString("PCAN_USBBUS1"));
    pump(120);
    CHK("通道打开信号", opened);
    pump(120);
    CHK("连接后自动进入 S1 握手", lastState == (int)UpgradeController::S1_Handshake);
    CHK("worker 发出 0x01 广播", txCmdCount(BL_CMD_TERMINATE, BL_ID_BROADCAST) >= 2);
    CHK("worker 发出 0x02 枚举", txCmdCount(BL_CMD_ENUM, BL_ID_BROADCAST) >= 1);

    /* 桩设备上电：回 0x82 枚举应答 */
    {
        quint8 d[8] = { BL_CMD_ENUM_REPLY, 0x07U, (quint8)'A', 1U, 1U, 4U,
                        0x34U, 0x12U };
        mkPush(BL_ID_DEV2PC(3), PCAN_MESSAGE_STANDARD, 8U, d);
    }
    pump(200);
    CHK("帧注入后进入 S2", lastState == (int)UpgradeController::S2_Ready);
    mkResetTx();
    pump(120);
    CHK("S2 后 worker 停止 0x01 广播",
        txCmdCount(BL_CMD_TERMINATE, BL_ID_BROADCAST) == 0);

    post(w, CanWorker::CmdSelectNode, 3U);
    pump(120);
    CHK("选设备后 worker 发 0x03",
        txCmdCount(BL_CMD_INFO_QUERY, BL_ID_PC2DEV(3)) >= 1);

    /* 0x83 双帧注入 → 设备信息信号 */
    {
        quint8 d1[8] = { BL_CMD_INFO_REPORT, 0x07U, (quint8)'A', 1U, 1U, 4U, 96U, 0U };
        quint8 d2[7] = { BL_CMD_INFO_REPORT, 0U, 0U, 0x11U, 0x22U, 0x33U, 0x44U };
        mkPush(BL_ID_DEV2PC(3), PCAN_MESSAGE_STANDARD, 8U, d1);
        mkPush(BL_ID_DEV2PC(3), PCAN_MESSAGE_STANDARD, 7U, d2);
    }
    bool gotInfo = false;
    QObject::connect(w.controller(), &UpgradeController::deviceInfo,
                     [&](quint8, quint16, quint8, int, int, quint32, quint32) {
                         gotInfo = true;
                     });
    pump(150);
    CHK("worker 收帧 → 0x83 双帧拼接信号", gotInfo);

    w.stop();
    printf("=== 结果：PASS %d / FAIL %d ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
