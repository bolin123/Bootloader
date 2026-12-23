/**
 * @file    canalyst_driver_test.cpp
 * @brief   CANalyst-2 驱动 PC 侧验证：ControlCAN.dll 桩 + 帧/时序/错误路径
 * @note    先编译 canalyst_mock.c 生成 canalyst_mock.dll，放到本测试 exe 同目录。
 */
#include <QCoreApplication>
#include <QLibrary>
#include <QString>
#include <stdio.h>
#include <string.h>
#include "CanalystDriver.h"
#include "ControlCAN.h"

static int g_pass = 0, g_fail = 0;
#define CHK(name, cond) do { \
    if (cond) { g_pass++; } \
    else      { g_fail++; printf("  FAIL  %s  (line %d)\n", name, __LINE__); } \
} while (0)

typedef void  (*PfnReset)(void);
typedef void  (*PfnPushRx)(UINT, BYTE, BYTE, BYTE, const BYTE *);
typedef int   (*PfnTxCount)(void);
typedef int   (*PfnTxAt)(int, PVCI_CAN_OBJ);
typedef void  (*PfnGetCfg)(PVCI_INIT_CONFIG);
typedef int   (*PfnGetInt)(void);
typedef DWORD (*PfnGetDword)(void);
typedef void  (*PfnSetCanNum)(int);

static PfnReset      mkReset = 0;
static PfnPushRx     mkPush  = 0;
static PfnTxCount    mkTxCnt = 0;
static PfnTxAt       mkTxAt  = 0;
static PfnGetCfg     mkCfg   = 0;
static PfnGetInt     mkOpenCnt = 0, mkCloseCnt = 0, mkStartCnt = 0,
                     mkResetCnt = 0, mkClearCnt = 0, mkInitFlag = 0;
static PfnGetDword   mkDev = 0, mkInd = 0, mkCh = 0;
static PfnSetCanNum  mkSetCanNum = 0;

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QString dll = QCoreApplication::applicationDirPath() + "/canalyst_mock.dll";
    QLibrary lib(dll);
    VCI_INIT_CONFIG cfg;
    VCI_CAN_OBJ tx;
    CanFrame f, r;
    QString err;
    QVector<CanChannelInfo> chans;
    quint8 d8[8] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    quint8 d4[4] = { 0xAA, 0xBB, 0xCC, 0xDD };

    printf("=== CANalyst-2 驱动 PC 侧验证 ===\n");
    CHK("加载 mock dll", lib.load());
    mkReset      = (PfnReset)lib.resolve("Mock_Reset");
    mkPush       = (PfnPushRx)lib.resolve("Mock_PushRx");
    mkTxCnt      = (PfnTxCount)lib.resolve("Mock_GetTxCount");
    mkTxAt       = (PfnTxAt)lib.resolve("Mock_GetTxAt");
    mkCfg        = (PfnGetCfg)lib.resolve("Mock_GetInitCfg");
    mkOpenCnt    = (PfnGetInt)lib.resolve("Mock_GetOpenCnt");
    mkCloseCnt   = (PfnGetInt)lib.resolve("Mock_GetCloseCnt");
    mkStartCnt   = (PfnGetInt)lib.resolve("Mock_GetStartCnt");
    mkResetCnt   = (PfnGetInt)lib.resolve("Mock_GetResetCnt");
    mkClearCnt   = (PfnGetInt)lib.resolve("Mock_GetClearCnt");
    mkInitFlag   = (PfnGetInt)lib.resolve("Mock_GetInitFlag");
    mkDev        = (PfnGetDword)lib.resolve("Mock_GetLastDev");
    mkInd        = (PfnGetDword)lib.resolve("Mock_GetLastInd");
    mkCh         = (PfnGetDword)lib.resolve("Mock_GetLastCh");
    mkSetCanNum  = (PfnSetCanNum)lib.resolve("Mock_SetCanNum");
    CHK("解析 mock 控制符号", mkReset && mkPush && mkTxCnt && mkTxAt && mkCfg &&
        mkOpenCnt && mkCloseCnt && mkStartCnt && mkResetCnt && mkClearCnt &&
        mkInitFlag && mkDev && mkInd && mkCh && mkSetCanNum);
    if (!mkReset) return 1;
    mkReset();

    /* ---- handle 编码 ---- */
    CHK("CANalyst handle 基准 0x00040000", canalystMakeHandle(0U, 0U) == 0x00040000U);
    CHK("CANalyst handle CAN1", canalystMakeHandle(0U, 1U) == 0x00040001U);
    CHK("PCAN handle 不误判", !canalystIsHandle(0x51U));
    CHK("CANalyst handle 可反解", canalystDevInd(0x00040102U) == 1U &&
                                  canalystCanInd(0x00040102U) == 2U);

    /* ---- 未加载错误路径 ---- */
    {
        CanalystDriver bare;
        err = "x";
        CHK("未加载时 openChannel 失败", !bare.openChannel(0x00040000U, &err) && !err.isEmpty());
        CHK("未加载时 scanChannels 为空", bare.scanChannels().isEmpty());
    }

    CanalystDriver drv;
    CHK("deviceName", drv.deviceName() == QString("CANalyst-2"));
    CHK("defaultDll", drv.defaultDll() == QString("ControlCAN.dll"));
    CHK("load ControlCAN 桩", drv.load(dll, &err));
    CHK("isLoaded", drv.isLoaded());
    CHK("receiveEvent 为 0（1 ms 轮询）", drv.receiveEvent() == 0);

    /* ---- 扫描 ---- */
    chans = drv.scanChannels();
    CHK("扫描出 2 个通道", chans.size() == 2);
    if (chans.size() == 2) {
        CHK("通道 0 handle", chans[0].handle == 0x00040000U);
        CHK("通道 1 handle", chans[1].handle == 0x00040001U);
        CHK("通道标签 CAN0/CAN1", chans[0].label.contains("CAN0") &&
                                  chans[1].label.contains("CAN1"));
        CHK("通道均可用", chans[0].available && chans[1].available);
    }
    CHK("scan 打开并释放设备", mkOpenCnt() == 1 && mkCloseCnt() == 1);
    CHK("scan 使用 VCI_USBCAN2(4)", mkDev() == VCI_USBCAN2);

    /* ---- 非法 handle ---- */
    err = "x";
    CHK("非法 handle 被拒绝", !drv.openChannel(0x51U, &err) && !err.isEmpty());
    CHK("非法 handle 未打开设备", !drv.isOpen());

    /* ---- 打开 CAN1 ---- */
    CHK("openChannel CAN1", drv.openChannel(0x00040001U, &err));
    CHK("isOpen", drv.isOpen());
    CHK("VCI_InitCAN 被调用", mkInitFlag() == 1);
    memset(&cfg, 0, sizeof(cfg));
    mkCfg(&cfg);
    CHK("250K Timing0=0x01", cfg.Timing0 == 0x01U);
    CHK("250K Timing1=0x1C", cfg.Timing1 == 0x1CU);
    CHK("AccMask 全接收", cfg.AccMask == 0xFFFFFFFFU);
    CHK("AccCode=0", cfg.AccCode == 0U);
    CHK("Filter=1 / Mode=0", cfg.Filter == 1U && cfg.Mode == 0U);
    CHK("设备类型/索引/通道正确", mkDev() == VCI_USBCAN2 && mkInd() == 0U && mkCh() == 1U);
    CHK("StartCAN / ClearBuffer 被调用", mkStartCnt() >= 1 && mkClearCnt() >= 1);

    /* ---- 发送 ---- */
    f.id = 0x09FU; f.dlc = 8U; f.flags = 0U; memcpy(f.data, d8, 8);
    CHK("write 标准数据帧", drv.write(f, &err));
    CHK("桩收到 1 帧", mkTxCnt() == 1);
    if (mkTxAt(0, &tx)) {
        CHK("VCI_CAN_OBJ.ID", tx.ID == 0x09FU);
        CHK("VCI_CAN_OBJ.DataLen", tx.DataLen == 8U);
        CHK("VCI_CAN_OBJ.Data", memcmp(tx.Data, d8, 8) == 0);
        CHK("标准帧/正常发送", tx.ExternFlag == 0U && tx.RemoteFlag == 0U &&
                               tx.SendType == 0U);
    } else {
        CHK("VCI_CAN_OBJ 可取回", false);
    }
    f.dlc = 0U;
    CHK("DLC=0 被拒绝", !drv.write(f, &err));
    f.dlc = 9U;
    CHK("DLC=9 被拒绝", !drv.write(f, &err));
    f.dlc = 8U; f.flags = CAN_FLAG_EXTENDED;
    CHK("扩展帧被拒绝", !drv.write(f, &err));
    CHK("txCount 只计成功帧", drv.txCount() == 1U);

    /* ---- 接收 ---- */
    err = "x";
    CHK("空队列 read 返回 false 且 err 为空", !drv.read(&r, &err) && err.isEmpty());
    mkPush(0x082U, 8U, 0U, 0U, d8);
    mkPush(0x123U, 4U, 1U, 0U, d4);
    CHK("read 第一帧", drv.read(&r, &err));
    CHK("第一帧 ID/DLC", r.id == 0x082U && r.dlc == 8U);
    CHK("第一帧数据", memcmp(r.data, d8, 8) == 0);
    CHK("第一帧标准 flags", r.flags == 0U);
    CHK("TimeStamp 0.1ms -> us", r.tsUs == 12300ULL);
    CHK("read 第二帧", drv.read(&r, &err));
    CHK("第二帧 ID/DLC", r.id == 0x123U && r.dlc == 4U);
    CHK("第二帧数据", memcmp(r.data, d4, 4) == 0);
    CHK("第二帧扩展 flags", (r.flags & CAN_FLAG_EXTENDED) != 0U);
    CHK("rxCount=2", drv.rxCount() == 2U);
    err = "x";
    CHK("抽干后 read 为空", !drv.read(&r, &err) && err.isEmpty());

    /* ---- reset / close / unload ---- */
    CHK("reset 成功", drv.reset(&err));
    CHK("VCI_ResetCAN 被调用", mkResetCnt() == 1);
    drv.close();
    CHK("close 后 isOpen=false", !drv.isOpen());
    err = "x";
    CHK("close 后 write 失败", !drv.write(f, &err) && !err.isEmpty());
    drv.unload();
    CHK("unload 后 isLoaded=false", !drv.isLoaded());
    CHK("errorCount 有记录", drv.errorCount() > 0U);

    printf("=== 结果：PASS %d / FAIL %d ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
