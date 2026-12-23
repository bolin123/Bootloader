/**
 * @file    pcan_mock.c
 * @brief   PCANBasic.dll 可控桩（仅用于 PC 侧行为验证，不参与交付）
 *          编译：gcc -shared -o pcan_mock.dll pcan_mock.c -I ../thirdparty
 * @note    v2：增加 TX 历史（512 帧）与临界区，支持 worker 线程端到端测试。
 */
#include <string.h>
#include <windows.h>
#include "PCANBasic.h"

#define MAX_RX 32
#define MAX_TX 512
static TPCANMsg   g_rx[MAX_RX];
static int        g_rxHead = 0, g_rxTail = 0;
static TPCANMsg   g_tx[MAX_TX];
static int        g_txCount = 0;
static TPCANMsg   g_lastTx;
static TPCANStatus g_initResult = PCAN_ERROR_OK;
static DWORD       g_devNumber = 0x1234UL;
static TPCANStatus g_writeResult = PCAN_ERROR_OK;
static CRITICAL_SECTION g_cs;
static int        g_csReady = 0;

__declspec(dllexport) void Mock_Reset(void)
{
    EnterCriticalSection(&g_cs);
    memset(g_rx, 0, sizeof(g_rx));
    memset(g_tx, 0, sizeof(g_tx));
    memset(&g_lastTx, 0, sizeof(g_lastTx));
    g_rxHead = g_rxTail = 0;
    g_txCount = 0;
    g_initResult = PCAN_ERROR_OK;
    g_writeResult = PCAN_ERROR_OK;
    g_devNumber = 0x1234UL;
    LeaveCriticalSection(&g_cs);
}
__declspec(dllexport) void Mock_SetInitResult(TPCANStatus st) { g_initResult = st; }
__declspec(dllexport) void Mock_SetWriteResult(TPCANStatus st) { g_writeResult = st; }
__declspec(dllexport) void Mock_PushRx(DWORD id, BYTE type, BYTE len, const BYTE *data)
{
    int n = (len > 8) ? 8 : len;
    TPCANMsg *m;
    EnterCriticalSection(&g_cs);
    m = &g_rx[g_rxTail];
    memset(m, 0, sizeof(*m));
    m->ID = id; m->MSGTYPE = type; m->LEN = len;
    memcpy(m->DATA, data, (size_t)n);
    g_rxTail = (g_rxTail + 1) % MAX_RX;
    LeaveCriticalSection(&g_cs);
}
__declspec(dllexport) void Mock_GetLastTx(TPCANMsg *out)
{
    EnterCriticalSection(&g_cs); *out = g_lastTx; LeaveCriticalSection(&g_cs);
}
__declspec(dllexport) int Mock_GetTxCount(void)
{
    int n; EnterCriticalSection(&g_cs); n = g_txCount; LeaveCriticalSection(&g_cs); return n;
}
__declspec(dllexport) int Mock_GetTxAt(int idx, TPCANMsg *out)
{
    int ok = 0;
    EnterCriticalSection(&g_cs);
    if ((idx >= 0) && (idx < g_txCount) && (out != 0)) { *out = g_tx[idx]; ok = 1; }
    LeaveCriticalSection(&g_cs);
    return ok;
}
__declspec(dllexport) void Mock_ResetTx(void)
{
    EnterCriticalSection(&g_cs); g_txCount = 0; LeaveCriticalSection(&g_cs);
}

__declspec(dllexport) TPCANStatus __stdcall CAN_Initialize(TPCANHandle ch, TPCANBaudrate b,
                                                          TPCANType t, DWORD io, WORD irq)
{ (void)ch;(void)b;(void)t;(void)io;(void)irq; return g_initResult; }
__declspec(dllexport) TPCANStatus __stdcall CAN_Uninitialize(TPCANHandle ch)
{ (void)ch; return PCAN_ERROR_OK; }
__declspec(dllexport) TPCANStatus __stdcall CAN_Reset(TPCANHandle ch)
{ (void)ch; return PCAN_ERROR_OK; }
__declspec(dllexport) TPCANStatus __stdcall CAN_GetStatus(TPCANHandle ch)
{ (void)ch; return PCAN_ERROR_OK; }
__declspec(dllexport) TPCANStatus __stdcall CAN_Write(TPCANHandle ch, TPCANMsg *msg)
{
    (void)ch;
    EnterCriticalSection(&g_cs);
    g_lastTx = *msg;
    if (g_txCount < MAX_TX) { g_tx[g_txCount++] = *msg; }
    LeaveCriticalSection(&g_cs);
    return g_writeResult;
}
__declspec(dllexport) TPCANStatus __stdcall CAN_Read(TPCANHandle ch, TPCANMsg *msg,
                                                     TPCANTimestamp *ts)
{
    (void)ch;
    EnterCriticalSection(&g_cs);
    if (g_rxHead == g_rxTail) { LeaveCriticalSection(&g_cs); return PCAN_ERROR_QRCVEMPTY; }
    *msg = g_rx[g_rxHead];
    g_rxHead = (g_rxHead + 1) % MAX_RX;
    LeaveCriticalSection(&g_cs);
    if (ts != 0) { ts->millis = 1000UL; ts->millis_overflow = 0; ts->micros = 250U; }
    return PCAN_ERROR_OK;
}
__declspec(dllexport) TPCANStatus __stdcall CAN_GetValue(TPCANHandle ch, TPCANParameter p,
                                                        void *buf, DWORD len)
{
    (void)ch;
    if (p == PCAN_RECEIVE_EVENT) { if (buf && len >= sizeof(HANDLE)) { *(HANDLE *)buf = (HANDLE)0x1234; return PCAN_ERROR_OK; } }
    if (p == PCAN_DEVICE_NUMBER) { if (buf && len >= sizeof(DWORD)) { *(DWORD *)buf = g_devNumber; return PCAN_ERROR_OK; } }
    return PCAN_ERROR_ILLPARAMVAL;
}
__declspec(dllexport) TPCANStatus __stdcall CAN_SetValue(TPCANHandle ch, TPCANParameter p,
                                                        void *buf, DWORD len)
{ (void)ch;(void)p;(void)buf;(void)len; return PCAN_ERROR_OK; }
__declspec(dllexport) TPCANStatus __stdcall CAN_GetErrorText(TPCANStatus err, WORD lang, char *buf)
{ (void)err;(void)lang; if (buf) { strcpy(buf, "MOCK ERROR TEXT"); } return PCAN_ERROR_OK; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *p)
{
    (void)h;(void)p;
    if (reason == DLL_PROCESS_ATTACH) { InitializeCriticalSection(&g_cs); g_csReady = 1; }
    else if ((reason == DLL_PROCESS_DETACH) && g_csReady) { DeleteCriticalSection(&g_cs); g_csReady = 0; }
    return TRUE;
}
