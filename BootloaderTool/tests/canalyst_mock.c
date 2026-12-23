/**
 * @file    canalyst_mock.c
 * @brief   ControlCAN.dll 的 PC 侧桩，用于验证 CanalystDriver（不接真机）
 * @note    编译（Qt 5.13.2 MinGW 7.3 64-bit）：
 *          g++ -x c++ -shared -O2 -o canalyst_mock.dll canalyst_mock.c -I../thirdparty
 *          导出名在 x64 下无修饰，与真实 ControlCAN.dll 一致。
 */
#include <string.h>
#include "ControlCAN.h"

#define EXPORT extern "C" __declspec(dllexport)

static VCI_CAN_OBJ    g_rx[64];
static int            g_rxNum = 0;
static VCI_CAN_OBJ    g_tx[64];
static int            g_txNum = 0;
static VCI_INIT_CONFIG g_cfg;
static int            g_inited  = 0;
static int            g_openCnt = 0;
static int            g_closeCnt = 0;
static int            g_startCnt = 0;
static int            g_resetCnt = 0;
static int            g_clearCnt = 0;
static int            g_canNum  = 2;
static DWORD          g_lastDev = 0;
static DWORD          g_lastInd = 0;
static DWORD          g_lastCh  = 0;

EXPORT DWORD __stdcall VCI_OpenDevice(DWORD DeviceType, DWORD DeviceInd, DWORD Reserved)
{
    (void)Reserved;
    g_openCnt++;
    g_lastDev = DeviceType;
    g_lastInd = DeviceInd;
    return (DeviceType == VCI_USBCAN2) ? STATUS_OK : STATUS_ERR;
}

EXPORT DWORD __stdcall VCI_CloseDevice(DWORD DeviceType, DWORD DeviceInd)
{
    (void)DeviceType; (void)DeviceInd;
    g_closeCnt++;
    return STATUS_OK;
}

EXPORT DWORD __stdcall VCI_InitCAN(DWORD DeviceType, DWORD DeviceInd,
                                  DWORD CANInd, PVCI_INIT_CONFIG pInitConfig)
{
    (void)DeviceType; (void)DeviceInd;
    g_lastCh = CANInd;
    if (pInitConfig == 0) return STATUS_ERR;
    memcpy(&g_cfg, pInitConfig, sizeof(g_cfg));
    g_inited = 1;
    return STATUS_OK;
}

EXPORT DWORD __stdcall VCI_ReadBoardInfo(DWORD DeviceType, DWORD DeviceInd,
                                        PVCI_BOARD_INFO pInfo)
{
    (void)DeviceType; (void)DeviceInd;
    if (pInfo == 0) return STATUS_ERR;
    memset(pInfo, 0, sizeof(*pInfo));
    pInfo->can_Num = (BYTE)g_canNum;
    pInfo->hw_Version = 0x0100;
    return STATUS_OK;
}

EXPORT ULONG __stdcall VCI_GetReceiveNum(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd)
{
    (void)DeviceType; (void)DeviceInd; (void)CANInd;
    return (ULONG)g_rxNum;
}

EXPORT DWORD __stdcall VCI_ClearBuffer(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd)
{
    (void)DeviceType; (void)DeviceInd; (void)CANInd;
    g_clearCnt++;
    g_rxNum = 0;
    return STATUS_OK;
}

EXPORT DWORD __stdcall VCI_StartCAN(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd)
{
    (void)DeviceType; (void)DeviceInd;
    g_lastCh = CANInd;
    g_startCnt++;
    return STATUS_OK;
}

EXPORT DWORD __stdcall VCI_ResetCAN(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd)
{
    (void)DeviceType; (void)DeviceInd; (void)CANInd;
    g_resetCnt++;
    g_rxNum = 0;
    return STATUS_OK;
}

EXPORT ULONG __stdcall VCI_Transmit(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd,
                                   PVCI_CAN_OBJ pSend, ULONG Len)
{
    ULONG i;
    (void)DeviceType; (void)DeviceInd;
    g_lastCh = CANInd;
    for (i = 0; i < Len; i++) {
        if (g_txNum >= 64) break;
        memcpy(&g_tx[g_txNum++], &pSend[i], sizeof(VCI_CAN_OBJ));
    }
    return i;
}

EXPORT ULONG __stdcall VCI_Receive(DWORD DeviceType, DWORD DeviceInd, DWORD CANInd,
                                  PVCI_CAN_OBJ pReceive, ULONG Len, INT WaitTime)
{
    ULONG n = 0;
    (void)DeviceType; (void)DeviceInd; (void)WaitTime;
    g_lastCh = CANInd;
    while ((g_rxNum > 0) && (n < Len)) {
        memcpy(&pReceive[n], &g_rx[0], sizeof(VCI_CAN_OBJ));
        memmove(&g_rx[0], &g_rx[1], (size_t)(g_rxNum - 1) * sizeof(VCI_CAN_OBJ));
        g_rxNum--;
        n++;
    }
    return n;
}

/* ---------------- 测试控制接口 ---------------- */
EXPORT void Mock_Reset(void)
{
    memset(g_rx, 0, sizeof(g_rx));
    memset(g_tx, 0, sizeof(g_tx));
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_rxNum = 0; g_txNum = 0; g_inited = 0;
    g_openCnt = 0; g_closeCnt = 0; g_startCnt = 0;
    g_resetCnt = 0; g_clearCnt = 0; g_canNum = 2;
    g_lastDev = 0; g_lastInd = 0; g_lastCh = 0;
}

EXPORT void Mock_PushRx(UINT id, BYTE len, BYTE externFlag, BYTE remoteFlag,
                        const BYTE *data)
{
    VCI_CAN_OBJ o;
    if (g_rxNum >= 64) return;
    memset(&o, 0, sizeof(o));
    o.ID = id;
    o.DataLen = (len > 8) ? 8 : len;
    o.ExternFlag = externFlag;
    o.RemoteFlag = remoteFlag;
    o.TimeFlag = 1;
    o.TimeStamp = 123U;
    memcpy(o.Data, data, (size_t)o.DataLen);
    memcpy(&g_rx[g_rxNum++], &o, sizeof(o));
}

EXPORT int  Mock_GetTxCount(void) { return g_txNum; }
EXPORT int  Mock_GetTxAt(int i, PVCI_CAN_OBJ o)
{
    if ((i < 0) || (i >= g_txNum)) return 0;
    memcpy(o, &g_tx[i], sizeof(*o));
    return 1;
}
EXPORT void Mock_GetInitCfg(PVCI_INIT_CONFIG c) { memcpy(c, &g_cfg, sizeof(*c)); }
EXPORT int  Mock_GetOpenCnt(void)  { return g_openCnt; }
EXPORT int  Mock_GetCloseCnt(void) { return g_closeCnt; }
EXPORT int  Mock_GetStartCnt(void) { return g_startCnt; }
EXPORT int  Mock_GetResetCnt(void) { return g_resetCnt; }
EXPORT int  Mock_GetClearCnt(void) { return g_clearCnt; }
EXPORT int  Mock_GetInitFlag(void) { return g_inited; }
EXPORT DWORD Mock_GetLastDev(void) { return g_lastDev; }
EXPORT DWORD Mock_GetLastInd(void) { return g_lastInd; }
EXPORT DWORD Mock_GetLastCh(void)  { return g_lastCh; }
EXPORT void Mock_SetCanNum(int n)  { g_canNum = n; }
