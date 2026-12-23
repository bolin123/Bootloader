/**
 * @file    PCANBasic.h
 * @brief   PEAK PCANBasic API 的最小子集（P1 工程骨架用）
 * @note    联调前请用 PEAK 驱动安装包中的官方 PCANBasic.h 覆盖本文件，并核对
 *          常量值与函数签名。已核对 C:/Windows/System32/PCANBasic.dll 导出符号：
 *          CAN_Initialize / CAN_Uninitialize / CAN_Reset / CAN_GetStatus /
 *          CAN_Read / CAN_Write / CAN_GetValue / CAN_SetValue /
 *          CAN_GetErrorText / CAN_LookUpChannel / CAN_FilterMessages ...
 *          本子集只声明工程实际用到的 9 个 API。调用约定 __stdcall。
 */
#ifndef PCANBASIC_H
#define PCANBASIC_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef BYTE  TPCANHandle;
typedef WORD   TPCANBaudrate;
typedef BYTE   TPCANType;
typedef BYTE   TPCANMessageType;
typedef BYTE   TPCANParameter;
typedef DWORD  TPCANStatus;
typedef char   LPSTR_PCAN;

/* ---- 通道句柄（PEAK 公开定义） ---- */
#define PCAN_NONEBUS                0x00U
#define PCAN_USBBUS1                0x51U
#define PCAN_USBBUS2                0x52U
#define PCAN_USBBUS3                0x53U
#define PCAN_USBBUS4                0x54U
#define PCAN_USBBUS5                0x55U
#define PCAN_USBBUS6                0x56U
#define PCAN_USBBUS7                0x57U
#define PCAN_USBBUS8                0x58U
#define PCAN_USB_HANDLE_FIRST       PCAN_USBBUS1
#define PCAN_USB_HANDLE_LAST        PCAN_USBBUS8

/* ---- 位时间编码（Btr0Btr1 16 位值） ---- */
#define PCAN_BAUD_1M                0x0014U
#define PCAN_BAUD_500K              0x001CU
#define PCAN_BAUD_250K              0x011CU
#define PCAN_BAUD_125K              0x031CU
#define PCAN_BAUD_100K              0x432FU

/* ---- 报文类型 ---- */
#define PCAN_MESSAGE_STANDARD       0x00U
#define PCAN_MESSAGE_RTR            0x01U
#define PCAN_MESSAGE_EXTENDED       0x02U
#define PCAN_MESSAGE_FD             0x04U
#define PCAN_MESSAGE_STATUS         0x80U

/* ---- TPCANParameter（PEAK 公开定义，联调前核对） ---- */
#define PCAN_DEVICE_NUMBER           0x01U
#define PCAN_RECEIVE_EVENT           0x03U
#define PCAN_MESSAGE_FILTER          0x04U
#define PCAN_CHANNEL_CONDITION      0x0DU
#define PCAN_BUSOFF_AUTORESET       0x07U
#define PCAN_LISTEN_ONLY            0x08U

/* ---- 错误码（PEAK 公开定义，联调前核对） ---- */
#define PCAN_ERROR_OK               0x00000UL
#define PCAN_ERROR_XMTFULL          0x00001UL
#define PCAN_ERROR_OVERRUN          0x00002UL
#define PCAN_ERROR_BUSLIGHT         0x00004UL
#define PCAN_ERROR_BUSHEAVY         0x00008UL
#define PCAN_ERROR_BUSOFF           0x00010UL
#define PCAN_ERROR_QRCVEMPTY        0x00020UL
#define PCAN_ERROR_QOVERRUN         0x00040UL
#define PCAN_ERROR_QXMTFULL         0x00080UL
#define PCAN_ERROR_REGTEST          0x00100UL
#define PCAN_ERROR_NODRIVER         0x00200UL
#define PCAN_ERROR_HWINUSE          0x00400UL
#define PCAN_ERROR_NETINUSE         0x00800UL
#define PCAN_ERROR_ILLHW            0x01400UL
#define PCAN_ERROR_ILLPARAMVAL       0x01C00UL
#define PCAN_ERROR_ILLDATA          0x20000UL

/* ---- 语言 ---- */
#define PCAN_LANGUAGE_NEUTRAL       0x00U
#define PCAN_LANGUAGE_ENGLISH       0x02U

/* ---- 数据结构（默认对齐，sizeof(TPCANMsg) 应为 16） ---- */
typedef struct {
    DWORD             ID;
    TPCANMessageType  MSGTYPE;
    BYTE              LEN;
    BYTE              DATA[8];
} TPCANMsg;

typedef struct {
    DWORD  millis;
    WORD   millis_overflow;
    WORD   micros;
} TPCANTimestamp;

/* ---- API 声明（与 dll 导出符号一致） ---- */
#define PCANAPI __stdcall

TPCANStatus PCANAPI CAN_Initialize(TPCANHandle Channel, TPCANBaudrate Btr0Btr1,
                                   TPCANType HwType, DWORD IOPort, WORD Interrupt);
TPCANStatus PCANAPI CAN_Uninitialize(TPCANHandle Channel);
TPCANStatus PCANAPI CAN_Reset(TPCANHandle Channel);
TPCANStatus PCANAPI CAN_GetStatus(TPCANHandle Channel);
TPCANStatus PCANAPI CAN_Read(TPCANHandle Channel, TPCANMsg *MessageBuffer,
                            TPCANTimestamp *TimestampBuffer);
TPCANStatus PCANAPI CAN_Write(TPCANHandle Channel, TPCANMsg *MessageBuffer);
TPCANStatus PCANAPI CAN_GetValue(TPCANHandle Channel, TPCANParameter Parameter,
                                void *Buffer, DWORD BufferLength);
TPCANStatus PCANAPI CAN_SetValue(TPCANHandle Channel, TPCANParameter Parameter,
                                void *Buffer, DWORD BufferLength);
TPCANStatus PCANAPI CAN_GetErrorText(TPCANStatus Error, WORD Language, char *Buffer);

#ifdef __cplusplus
}
#endif

#endif /* PCANBASIC_H */
